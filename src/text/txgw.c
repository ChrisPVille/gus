/* txgw.c -- the native .gw format, version 1. See docs/formats/gw.md. */
#include "tx_fmt.h"
#include "guschar.h"
#include "guscore.h"
#include <string.h>

/* As in txbuild.c. */
#ifdef __GNUC__
#pragma GCC optimize ("O2", "no-ivopts", "no-tree-slsr", "no-tree-forwprop", \
                      "no-tree-reassoc", "no-tree-coalesce-vars")
#define APART __attribute__((noinline))
#else
#define APART
#endif

#define LINE_CAP 288U       /* more than the longest property line */
#define PREFIX_CAP 80U      /* "@tag:flags" */
#define NAME_CAP 4U         /* longer than every known mark's name */
#define DEPTH_MAX 40U       /* marks and braces inside each other */
#define RAW_KEY "_raw"
#define RAW_KEY_LEN 4U

/* The marks, from outermost to innermost: mark i has attribute 1 << i. */
#define MARKS 11
static const char mark_name[MARKS][NAME_CAP] = {
    "b", "i", "u", "sup", "sub", "m", "s", "ins", "del", "fn", "f"
};
#define MARK_BITS 0x07FFU

/* Attributes of the marks named by one letter, 'a' to 'z', but for the field:
 * where one begins matters. */
static const u16 letter_mark[26] = {
    0, TXA_BOLD, 0, 0, 0, 0, 0, 0, TXA_ITALIC, 0, 0, 0, TXA_MONO, 0,
    0, 0, 0, 0, TXA_STRIKE, 0, TXA_UNDER, 0, 0, 0, 0, 0
};

/* Attribute of a mark's name, or 0. */
static u16 known_mark(const u8 *name, u16 n)
{
    u16 i;

    if (n == 0 || n >= NAME_CAP)
        return 0;
    for (i = 0; i < MARKS; i++)
        if (mark_name[i][0] == (char)name[0] && mark_name[i][n] == '\0' &&
            (n == 1 || (mark_name[i][1] == (char)name[1] &&
                        (n == 2 || mark_name[i][2] == (char)name[2]))))
            return (u16)(1U << i);
    return 0;
}

/* Nonzero for a key that stands for a line kept as it was. */
static int is_raw_key(const char *key)
{
    if (strncmp(key, RAW_KEY, RAW_KEY_LEN) != 0)
        return 0;
    for (key += RAW_KEY_LEN; gus_isdigit((u8)*key); key++)
        ;
    return *key == '\0';
}

/* ================= reading ================= */

/* States of the inline parser. */
#define S_TEXT 0
#define S_SLASH 1           /* after a backslash */
#define S_NAME 2            /* in a mark's name, kept in `name` */
#define S_LONG 3            /* in an unknown name too long to keep */
#define S_RAW 4             /* inside the braces of an unknown mark */
#define S_RAWESC 5          /* there, after a backslash */
#define S_ANCHOR 6          /* in the number of an end of a range */

#define CMT_LINE 0x10000L   /* read_prefix: the line holds a comment, */
#define SUG_LINE 0x10001L   /* or what is known about a suggestion */
#define CMT_CAP (2 * TXC_TEXT_MAX + 100)

#define LITERAL 0xFFFFU     /* on the stack: a brace that is only text */

/* Paragraph flags of the file: with the mark it is not as the ranges say. It is
 * in that of a suggestion and not suggested, or in none and suggested by nobody in
 * particular, as is left when two people change a document at a time. */
#define NOT_INS (TXP_SUG_INS << 2)
#define NOT_DEL 0x8000U
/* The attribute of a mark of a line that says `pat`, in ranges of `sugs`. */
#define MARK_ATTR(pat, sugs) \
    ((u16)(((pat) & TXP_MASK) | (((sugs) ^ ((pat) >> 2)) & TXP_SUG)))

/* A paragraph line's start and what it means. Looking a tag up takes long
 * compared with everything else a line needs. */
#define KNOWN 16            /* a power of 2 */
#define KNOWN_LEN 12
typedef struct Known {
    u8 text[KNOWN_LEN];     /* "@tag:flags " with its space */
    u16 len;                /* 0 = none */
    u16 attr;
} Known;

typedef struct Loader {
    TxBld b;
    IoRd *r;
    u16 attr;               /* of the text now */
    u16 stack[DEPTH_MAX];   /* attribute outside each open mark */
    u16 depth;
    u32 over;               /* braces open beyond the stack, all text */
    u32 rawdepth;           /* braces open in an unknown mark */
    u8 state;
    u8 cr;                  /* a CR was read, perhaps of the line end */
    u8 nname;
    u8 name[NAME_CAP + 1];  /* after its backslash */
    u8 prefix[PREFIX_CAP];  /* of this paragraph line */
    u16 nprefix;
    Known known[KNOWN];     /* short ones met before */
    const Known *same;      /* the last of them */
    u32 indexed;            /* offset of the buffer `found` is about */
    const u8 **next;        /* mark in it, none before is of use */
    u16 nraw;               /* header lines kept as they were */
    u8 start;               /* S_ANCHOR: it is where the range starts, */
    u8 sug;                 /* that of a suggestion: its kind or 0 */
    u8 nid;                 /* and the digits so far */
    u8 id[5];
    u16 nins, ndel;         /* ranges of suggestions open here */
    u16 sugs;               /* for them, TXP_SUG_INS and _DEL */
    u16 tail;               /* attribute of the text before, 0 behind a mark
                             * around nothing */
    u16 first;              /* TXA_FIRST for the next character */
    u8 split;               /* the start or end of a range came since */
    u8 empty;               /* the mark opened last has no text yet */
    u8 line[LINE_CAP];      /* of the header */
} Loader;

/* Reads a whole line into l->line, with a NUL. Trailing CRs are dropped: a
 * property could not keep them from one round trip to the next. */
static int read_line(Loader *l)
{
    u8 *const line = l->line;
    u16 n;
    int rc = tx_line_read(l->r, line, LINE_CAP - 1, &n);

    if (rc < 0)
        return rc;
    if (rc == 0 && io_peek(l->r) >= 0)
        return GE_TOOBIG;
    while (n > 0 && line[n - 1] == '\r')
        n--;
    line[n] = '\0';
    return GE_OK;
}

static int read_first(Loader *l, const char *kind)
{
    const u8 *const line = l->line;
    char magic[32];
    const u16 n = gus_fmt(magic, sizeof magic, "%%gus %s ", kind);
    const u8 *p;
    int rc = read_line(l);

    if (rc != GE_OK)
        return rc == GE_EOF || rc == GE_TOOBIG ? GE_FORMAT : rc;
    if (strncmp((const char *)line, magic, n) != 0)
        return GE_FORMAT;
    if (strcmp((const char *)line + n, "1") == 0)
        return GE_OK;
    p = line + n;
    if (*p == '\0')
        return GE_FORMAT;
    for (; *p != '\0'; p++)
        if (!gus_isdigit(*p))
            return GE_FORMAT;
    return GE_VERSION;
}

/* A header line "%charset utf-8", which says what is in the file and is no
 * property: the one that writes the file decides. */
static const char utf8_line[] = "%charset utf-8";

/* The rest of the file is characters. Whether it says so matters only for
 * those that GUS has not. A file that does not say it may be UTF-8 all the same:
 * from an editor, or typed with the first version on a terminal that has it. Its
 * bytes must not be taken for characters of their own, since they would be
 * written as such. An old file in code page 1252 shows itself by what is no
 * UTF-8. */
static int all_utf8(const u8 *p, const u8 *end)
{
    u32 u;
    int k = 1;

    while (k > 0 && (p = io_high(p, end)) < end) {
        k = ch_get_utf8(p, (int)GUS_MIN(end - p, 4), &u);
        p += k;
    }
    return k >= 0;
}

#ifdef TX_WORDS
static const u8 *look_ahead(IoRd *r, const u8 *p);
#endif

static void begin_chars(Loader *l)
{
    IoRd *r = l->r;
    const u16 n = sizeof utf8_line - 1;

#ifdef TX_WORDS
    r->look = look_ahead;
#endif
    io_rd_chars(r, (r->len - r->pos > n &&
                    memcmp(r->data + r->pos, utf8_line, n) == 0) ||
                       all_utf8(r->data + r->pos, r->data + r->len)
                    ? IO_CH_GW : IO_CH_KEEP, 0);
}

/* Stores one header line as a property.
 * CONTRACT NOTE: a line whose value is too long for a property, or one more
 * than a document can hold, makes the file unreadable (GE_TOOBIG) rather
 * than being dropped without a word. A line that spells a key of the _raw<n>
 * kind is kept as a line, since it would be written back as one. */
static int read_prop(Loader *l)
{
    const u8 *const line = l->line;
    char key[TX_KEY_MAX + 1];
    const char *value;
    u16 n = 0;

    while (n <= TX_KEY_MAX && line[1 + n] != ' ' && line[1 + n] != '\0')
        n++;
    if (tx_name_ok(line + 1, n)) {
        memcpy(key, line + 1, n);
        key[n] = '\0';
        value = (const char *)line + 1 + n + (line[1 + n] == ' ');
        if (!is_raw_key(key))
            return tx_prop_set(l->b.d, key, value);
    }
    gus_fmt(key, sizeof key, "%s%u", RAW_KEY, (unsigned)++l->nraw);
    return tx_prop_set(l->b.d, key, (const char *)line);
}

/* io_peek(r) >= 0, without a call for most characters. */
#define MORE(r) ((r)->pos < (r)->len || io_peek(r) >= 0)

/* ---- inline marks ---- */

static void put_as(Loader *l, const u8 *s, u16 n, u16 attr)
{
    if (l->first && n > 0) {
        tx_bld_text(&l->b, s++, 1, (u16)(attr | l->first));
        l->first = 0;
        n--;
    }
    l->tail = attr;
    l->empty = l->split = 0;
    if (n > 0)
        tx_bld_text(&l->b, s, n, attr);
}

static void put_raw(Loader *l, const void *s, u16 n)
{
    put_as(l, (const u8 *)s, n, (u16)(l->attr | TXA_RAW));
}

/* The end of a mark, whose attribute is taken off. Notes side by side have a
 * mark around nothing between them: a second one that looks another way goes
 * on with the first without it. */
static void close_mark(Loader *l)
{
    l->attr = l->stack[l->depth];
    if (l->empty)
        l->tail = 0;
    l->empty = 0;
    if (!(l->attr & TXA_NOTE))
        l->first &= (u16)~TXA_NOTE_1;
    if (!(l->attr & TXA_FIELD))
        l->first &= (u16)~TXA_FIELD_1;
}

/* The name that was kept, with its backslash. */
static void put_name(Loader *l, int raw)
{
    l->name[0] = '\\';
    put_as(l, l->name, (u16)(l->nname + 1),
           (u16)(l->attr | (raw ? TXA_RAW : 0)));
}

/* A brace in the text. Outside of marks it need not balance. */
static void put_brace(Loader *l, u8 c)
{
    int show = 1;

    if (c == '{') {
        if (l->depth == 0)
            ;
        else if (l->depth < DEPTH_MAX)
            l->stack[l->depth++] = LITERAL;
        else
            l->over++;
    } else if (l->over > 0) {
        l->over--;
    } else if (l->depth > 0 && l->stack[--l->depth] != LITERAL) {
        close_mark(l);
        show = 0;
    }
    if (show)
        put_as(l, &c, 1, l->attr);
}

/* An end of the range of a suggestion; kind 0: the second. */
static void sug_end(Loader *l, u16 id, int kind)
{
    const int step = kind != 0 ? 1 : -1;
    int rc;

    if (l->b.rc != GE_OK)
        return;
    rc = tx_cmts_load_sug(l->b.d, id, kind, tx_bld_pos(&l->b));
    if (rc < 0) {
        l->b.rc = rc;
        return;
    }
    if (rc & TXC_INS)
        l->nins = (u16)(l->nins + step);
    else if (rc & TXC_DEL)
        l->ndel = (u16)(l->ndel + step);
    l->sugs = (u16)((l->nins > 0 ? TXP_SUG_INS : 0) |
                    (l->ndel > 0 ? TXP_SUG_DEL : 0));
}

/* The kind the second letter of "si", "sd", "sf" or "se" stands for, or -1. */
static int sug_kind(u8 c)
{
    return c == 'i' ? TXC_INS : c == 'd' ? TXC_DEL : c == 'f' ? TXC_FMT
         : c == 'e' ? 0 : -1;
}

/* A character of the number in "\\cs{12}" or "\\ce{12}", which stand where the
 * range of comment 12 starts and ends, or in the like of a suggestion. If it
 * is none the mark is an unknown one. */
static void feed_anchor(Loader *l, u8 c)
{
    char num[sizeof l->id + 1];
    i32 id = 0;

    if (gus_isdigit(c) && l->nid < sizeof l->id) {
        l->id[l->nid++] = c;
        return;
    }
    memcpy(num, l->id, l->nid);
    num[l->nid] = '\0';
    (void)gus_atoi(num, &id);
    if (c == '}' && id > 0 && id <= 0xFFFFL) {
        l->state = S_TEXT;
        l->split = 1;
        if (l->sug != 0xFF)
            sug_end(l, (u16)id, l->sug);
        else if (l->b.rc == GE_OK)
            l->b.rc = tx_cmts_load_anchor(l->b.d, (u16)id, l->start,
                                          tx_bld_pos(&l->b));
        return;
    }
    put_name(l, 1);
    put_raw(l, "{", 1);
    put_raw(l, l->id, l->nid);
    l->rawdepth = 1;
    l->state = S_RAW;
}

/* 1 if a mark that opens goes on with the one closed just before: they differ
 * in their look, or a range starts or ends between them. */
static int goes_on(const Loader *l, u16 bit)
{
    return (l->tail & bit) &&
           (l->split || ((l->tail ^ l->attr) & ~TXA_FIRST) != 0);
}

/* The brace after a name. */
static void open_mark(Loader *l)
{
    u16 bit = known_mark(l->name + 1, l->nname);

    l->state = S_TEXT;
    if (l->nname == 2 && l->name[1] == 'c' &&
        (l->name[2] == 's' || l->name[2] == 'e')) {
        l->start = (u8)(l->name[2] == 's');
        l->sug = 0xFF;
        l->nid = 0;
        l->state = S_ANCHOR;
    } else if (l->nname == 2 && l->name[1] == 's' &&
               sug_kind(l->name[2]) >= 0) {
        l->sug = (u8)sug_kind(l->name[2]);
        l->nid = 0;
        l->state = S_ANCHOR;
    } else if (bit == 0) {
        put_name(l, 1);
        put_raw(l, "{", 1);
        l->rawdepth = 1;
        l->state = S_RAW;
    } else if (l->depth < DEPTH_MAX) {
        l->stack[l->depth++] = l->attr;
        l->attr |= bit;
        l->empty = 1;
        if (bit == TXA_NOTE && !goes_on(l, bit))
            l->first |= TXA_NOTE_1;
        if (bit == TXA_FIELD && !goes_on(l, bit))
            l->first |= TXA_FIELD_1;
    } else {
        put_name(l, 0);        /* too deep: it stays text, and loses nothing */
        put_brace(l, '{');
    }
}

/* Takes one character of a paragraph's text through the parser. */
static void feed(Loader *l, u8 c)
{
    if (l->state == S_ANCHOR) {
        feed_anchor(l, c);
        if (l->state != S_RAW)
            return;                 /* else c is in the unknown mark */
    }
    switch (l->state) {
    case S_SLASH:
        l->state = S_TEXT;
        if (gus_isalpha(c)) {
            l->name[1] = c;
            l->nname = 1;
            l->state = S_NAME;
        } else if (c == '\\' || c == '{' || c == '}') {
            put_as(l, &c, 1, l->attr);
        } else {
            put_raw(l, "\\", 1);
            put_raw(l, &c, 1);
        }
        return;
    case S_NAME:
        if (c == '{') {
            open_mark(l);
            return;
        }
        if (gus_isalpha(c) && l->nname < NAME_CAP) {
            l->name[++l->nname] = c;
            return;
        }
        put_name(l, 1);
        l->state = S_LONG;
        break;
    case S_RAW:
        put_raw(l, &c, 1);
        if (c == '\\')
            l->state = S_RAWESC;
        else if (c == '{')
            l->rawdepth++;
        else if (c == '}' && --l->rawdepth == 0)
            l->state = S_TEXT;
        return;
    case S_RAWESC:
        put_raw(l, &c, 1);
        l->state = S_RAW;
        return;
    }
    if (l->state == S_LONG) {
        if (c == '{')
            l->rawdepth = 1;
        if (c == '{' || gus_isalpha(c)) {
            put_raw(l, &c, 1);
            l->state = (u8)(c == '{' ? S_RAW : S_LONG);
            return;
        }
        l->state = S_TEXT;
    }
    if (c == '\\')
        l->state = S_SLASH;
    else if (c == '{' || c == '}')
        put_brace(l, c);
    else
        put_as(l, &c, 1, l->attr);
}

/* Takes text from p up to the end of the line or of the bytes at hand;
 * returns where it stopped and sets *eol if that is after a LF. */
static const u8 *take_text(Loader *l, const u8 *p, const u8 *end, int *eol)
{
    const u8 *q;
    u16 bit;
    u8 c;

    while (p < end) {
        if (l->state != S_TEXT || l->cr) {
            c = *p++;
            if (c == '\n') {
                l->cr = 0;
                *eol = 1;
                break;
            }
            if (l->cr)
                feed(l, '\r');
            l->cr = (u8)(c == '\r');
            if (!l->cr)
                feed(l, c);
            continue;
        }
        /* The plain text up to the next mark in one piece. Outside of marks
         * a brace is only text. */
        for (q = p; (q = tx_scan_mark(q, end)) < end; q++)
            if ((*q != '{' && *q != '}') || l->depth > 0)
                break;
        if (q > p)
            put_as(l, p, (u16)(q - p), l->attr);
        if (q == end)
            return end;
        c = *q;
        p = q + 1;
        if (c == '\n') {
            *eol = 1;
            break;
        }
        if (c == '\r') {
            l->cr = 1;
            continue;
        }
        /* The usual marks, without the detour through feed. */
        if (l->depth < DEPTH_MAX) {
            if (c == '\\' && end - p > 1 && p[1] == '{' &&
                gus_islower(*p) && (bit = letter_mark[*p - 'a']) != 0) {
                l->stack[l->depth++] = l->attr;
                l->attr |= bit;
                l->empty = 1;
                p += 2;
                continue;
            }
            if (c == '}' && l->stack[l->depth - 1] != LITERAL) {
                l->depth--;
                close_mark(l);
                continue;
            }
        }
        feed(l, c);
    }
    return p;
}

/* Ends the text of a paragraph: completes what is still open, so that it
 * reads the same when it is written back. */
static void end_text(Loader *l)
{
    if (l->state == S_TEXT && !l->cr && l->depth == 0)
        return;
    if (l->cr)
        feed(l, '\r');
    switch (l->state) {
    case S_SLASH:
        put_as(l, (const u8 *)"\\", 1, l->attr);
        break;
    case S_NAME:
        put_name(l, 1);
        break;
    case S_RAWESC:
        put_raw(l, "\\", 1);
        /* fall through */
    case S_ANCHOR:
        if (l->state == S_ANCHOR)
            feed_anchor(l, 0);      /* gives it up */
        /* fall through */
    case S_RAW:
        for (; l->rawdepth > 0 && l->b.rc == GE_OK; l->rawdepth--)
            put_raw(l, "}", 1);
        break;
    }
    l->state = S_TEXT;
    l->cr = 0;
    l->attr = l->depth = 0;
    l->over = 0;
}

/* ---- paragraph lines ---- */

/* Paragraph attribute for a list of flags.
 * CONTRACT NOTE: unknown flags are dropped, as gw.md says; the interface has
 * no place for its "warning count". */
static u16 parse_flags(const u8 *p, const u8 *end)
{
    const u8 *q;
    u16 attr = 0, n;

    while (p < end) {
        for (q = p; q < end && *q != ','; q++)
            ;
        n = (u16)(q - p);
        if (n == 1 && *p == 'l')
            attr = (u16)((attr & ~TXP_ALIGN) | TXP_ALIGN_LEFT);
        else if (n == 1 && *p == 'c')
            attr = (u16)((attr & ~TXP_ALIGN) | TXP_ALIGN_CENTER);
        else if (n == 1 && *p == 'r')
            attr = (u16)((attr & ~TXP_ALIGN) | TXP_ALIGN_RIGHT);
        else if (n == 2 && memcmp(p, "pb", 2) == 0)
            attr |= TXP_BREAK;
        else if (n == 2 && memcmp(p, "kn", 2) == 0)
            attr |= TXP_KEEP;
        else if (n == 2 && memcmp(p, "xi", 2) == 0)
            attr |= NOT_INS;
        else if (n == 2 && memcmp(p, "xd", 2) == 0)
            attr |= NOT_DEL;
        p = q + 1;
    }
    return attr;
}

/* Where the start of a line of n bytes, the last a space, is remembered. */
static Known *known_at(Loader *l, const u8 *p, u16 n)
{
    return &l->known[(p[1] + p[n - 2] + n) & (KNOWN - 1)];
}

/* The attribute for the start of the line at p if it is a known one; steps
 * over it. Else -1. */
static i32 known_prefix(Loader *l, const u8 *p)
{
    const Known *k;
    u16 n = 1, i;

    if (l->r->len - l->r->pos < KNOWN_LEN)
        return -1;
    while (p[n] > ' ')
        if (++n == KNOWN_LEN)
            return -1;
    n++;
    k = known_at(l, p, n);
    if (k->len != n)
        return -1;
    for (i = 1; i < n; i++)
        if (p[i] != k->text[i])
            return -1;
    l->r->pos = (u16)(l->r->pos + n);
    l->same = k;
    return k->attr;
}

/* Looks up the tag and flags in l->prefix; returns as read_prefix. */
static i32 new_prefix(Loader *l)
{
    char tag[TX_KEY_MAX + 1];
    Known *known;
    u16 n = l->nprefix, k, attr;
    int id;

    for (k = 1; k < n && l->prefix[k] != ':'; k++)
        ;
    if (!tx_name_ok(l->prefix + 1, (u16)(k - 1)))
        return GE_FORMAT;
    memcpy(tag, l->prefix + 1, k - 1);
    tag[k - 1] = '\0';
    id = tx_style_id(l->b.d, tag, 1);
    if (id < 0)
        return id;
    attr = (u16)id;
    if (k < n)
        attr |= parse_flags(l->prefix + k + 1, l->prefix + n);
    if (n < KNOWN_LEN) {
        l->prefix[n] = ' ';
        known = known_at(l, l->prefix, (u16)(n + 1));
        memcpy(known->text, l->prefix, n + 1);
        known->len = (u16)(n + 1);
        known->attr = attr;
        l->same = known;
    }
    return attr;
}

/* Reads "@tag:flags" and the space after it. Returns the paragraph
 * attribute, or a GE_* code; if the line does not start like that, GE_FORMAT
 * with what was read in l->prefix. */
static i32 read_prefix(Loader *l)
{
    i32 attr;
    u16 n = 0;
    int c;

    while ((c = io_peek(l->r)) >= 0 && n < PREFIX_CAP &&
           (gus_islower(c) || c == '@' || c == ':' || c == ',' || c == '-' ||
            c == '_' || gus_isdigit(c))) {
        l->prefix[n++] = (u8)c;
        l->r->pos++;
    }
    l->nprefix = n;
    if (c == '\r') {
        /* The line end, or text that happens to be there? */
        l->r->pos++;
        l->cr = 1;
        c = io_peek(l->r);
        if (c >= 0 && c != '\n')
            return GE_FORMAT;
    }
    if (c >= 0 && c != ' ' && c != '\n')
        return GE_FORMAT;
    if (c == ' ' && n == 3 && memcmp(l->prefix, "@cm", 3) == 0) {
        l->r->pos++;
        return CMT_LINE;
    }
    if (c == ' ' && n == 3 && memcmp(l->prefix, "@sg", 3) == 0) {
        l->r->pos++;
        return SUG_LINE;
    }
    attr = new_prefix(l);
    if (attr >= 0 && c == ' ')
        l->r->pos++;
    return attr;
}

#ifdef TX_WORDS
static TxIndex found;
static Loader *reading;         /* for look_ahead() */

/* Makes the index of the buffer from p on, the next byte to be read, as far
 * as it goes, together with the checksum if there is one: that needs whole
 * words, which is why it begins at a multiple of 16 bytes. Returns 0 if it
 * cannot be made. */
static int more_index(Loader *l, const u8 *p)
{
    IoRd *r = l->r;
    GusSum *sum = NULL;
    const u8 *from = r->data;
    u16 n;

    if (((size_t)from & (TX_ALIGN - 1)) != 0)
        return 0;
    if (TX_INDEX_SUMS && r->sum_on && r->sum.npart == 0 &&
        (r->sum_from & 15) == 0) {
        sum = &r->sum;
        from += r->sum_from;
    } else {
        from += (u16)(p - from) & 0xFFF0U;
    }
    n = (u16)(r->data + r->len - from);
    if (n < 16)
        return 0;
    tx_index(&found, from, (u16)(n >> 4), sum);
    if (sum != NULL)
        r->sum_from = (u16)(found.to - r->data);
    l->indexed = r->offset;
    return 1;
}

/* IoRd.look: the index finds on its way what is not ASCII, so that a document
 * without it is looked through once. */
static const u8 *look_ahead(IoRd *r, const u8 *p)
{
    r->data = r->buf;
    if (more_index(reading, p) && !found.high && found.to > p) {
        reading->next = found.mark;
        return found.to;
    }
    reading->indexed = 0xFFFFFFFFUL;  /* the bytes will move */
    return NULL;
}

/* Reads paragraph lines as long as they are of the usual kind, in one go and
 * without giving up what it knows between them: nearly all of a document goes
 * through here. It stops before anything unusual and near the end of the
 * buffer. Returns 0 if that is at the start of a line.
 * Otherwise it is within a line, or if *eol is set at its end, and *pattr is
 * the attribute of the paragraph. */
#define QUICK_SAVE \
    (b->next = q, b->run = run, b->left = left, b->attr = last)
#define QUICK_LOAD \
    (q = b->next, run = b->run, left = b->left, last = b->attr)

/* Reads the number and brace of a suggestion's mark whose name is at p.
 * Returns what follows, or NULL for the general way. */
static const u8 *quick_end(Loader *l, const u8 *p, const u8 *end)
{
    const u8 *const last = end - p > 9 ? p + 8 : end;
    const int kind = sug_kind(p[1]);
    u16 id = 0;

    if (kind < 0 || end - p < 4 || p[2] != '{')
        return NULL;
    /* Four digits; with five the general way is taken. */
    for (p += 3; p < last && *p >= '0' && *p <= '9'; p++)
        id = (u16)(10 * id + (*p - '0'));
    if (p >= last || *p != '}' || id == 0 || id > 9999)
        return NULL;
    sug_end(l, id, kind);
    return p + 1;
}

static APART int quick_paras(Loader *l, u16 *pattr, int *eol)
{
    const u8 *p = l->r->data + l->r->pos;
    const u8 *s, *at, *end;
    const u8 **mark;
    const Known *k;
    TxBld *const b = &l->b;
    u8 *q = b->next;
    u16 *run = b->run;
    u16 left = b->left, last = b->attr, n;
    u16 attr = 0, pat = 0, depth = 0, bit;
    u8 c;
    int within = 0;

    if (b->rc != GE_OK || b->runs == 0 || l->same == NULL)
        return 0;
    while (l->indexed != l->r->offset || p >= found.to) {
        l->next = found.mark;
        if (!more_index(l, p))
            return 0;
    }
    end = found.to;
    mark = l->next;
    for (;;) {
        /* The start of a line. */
        if (end - p < KNOWN_LEN || *p != '@')
            break;
        k = l->same;
        for (s = p + 1, at = k->text + 1, n = (u16)(k->len - 1);
             n != 0 && *s == *at; n--) {
            s++;
            at++;
        }
        /* Without text the line end takes the place of the space. */
        if (n != 0 && (n != 1 || *s != '\n')) {
            for (n = 1; n < KNOWN_LEN && p[n] > ' '; n++)
                ;
            if (n == KNOWN_LEN)
                break;
            n++;
            k = known_at(l, p, n);
            if (k->len != n || memcmp(p, k->text, n) != 0)
                break;
            l->same = k;
            s = p + n;
        }
        pat = k->attr;
        p = s;
        within = 1;
        while (*mark < p)
            mark++;
        /* Its text. */
        for (;;) {
            s = p;
            for (;;) {
                p = *mark;
                if (p == end)
                    break;
                c = *p;
                mark++;
                if (depth != 0 || (c != '{' && c != '}'))
                    break;
            }
            n = (u16)(p - s);
            if (n + 2 * TX_BLD_RUN + 1 > left) {
                /* A chunk is full: the general way. */
                QUICK_SAVE;
                tx_bld_text(b, s, n, attr);
                if (b->rc != GE_OK || b->runs == 0 ||
                    b->left <= 2 * TX_BLD_RUN)
                    goto stop;
                QUICK_LOAD;
            } else if (n != 0) {
                if (last != attr) {
                    last = attr;
                    b->runs++;
                    *--run = attr;
                    *--run = 0;
                    left -= TX_BLD_RUN;
                }
                *run += n;
                left -= n;
                tx_copy(q, s, n);
                q += n;
            }
            if (p == end)
                goto out;
            if (c == '\n')
                break;
            if (c == '\\') {
                bit = 0;
                n = 3;
                if (end - p > 5) {
                    if (p[2] == '{' && p[1] >= 'a' && p[1] <= 'z') {
                        bit = letter_mark[p[1] - 'a'];
                    } else if (p[1] == 's') {
                        QUICK_SAVE;
                        s = quick_end(l, p + 1, end);
                        if (s != NULL) {
                            p = s;
                            mark += 2;      /* both braces */
                            if (b->rc != GE_OK)
                                goto stop;
                            continue;
                        }
                    } else if (p[4] == '{') {
                        n = 5;
                        if (p[1] == 'i' && p[2] == 'n' && p[3] == 's')
                            bit = TXA_SUG_INS;
                        else if (p[1] == 'd' && p[2] == 'e' && p[3] == 'l')
                            bit = TXA_SUG_DEL;
                    }
                }
                if (bit == 0 || depth >= DEPTH_MAX)
                    goto out;
                l->stack[depth++] = attr;
                attr |= bit;
                p += n;
                mark++;                 /* the brace */
            } else if (c == '}' && l->stack[depth - 1] != LITERAL) {
                attr = l->stack[--depth];
                p++;
            } else {
                goto out;
            }
        }
        /* Its end. */
        p++;
        if (depth != 0) {
            *eol = 1;
            break;
        }
        if ((l->sugs | (pat & ~TXP_MASK)) != 0)
            pat = MARK_ATTR(pat, l->sugs);
        if (last != pat) {
            last = pat;
            b->runs++;
            *--run = pat;
            *--run = 0;
            left -= TX_BLD_RUN;
        }
        ++*run;
        left--;
        *q++ = '\n';
        b->marks++;
        within = 0;
    }
out:
    QUICK_SAVE;
stop:
    /* What was not dealt with may be a mark. */
    while (mark > found.mark && mark[-1] >= p)
        mark--;
    l->next = mark;
    l->attr = attr;
    l->depth = depth;
    l->r->pos = (u16)(p - l->r->data);
    *pattr = pat;
    return within;
}
#else
#define quick_paras(l, pattr, eol) (*(pattr) = 0)
#endif

/* ---- comments ---- */

/* Takes "id parent state time author TAB text" apart, in place. Returns 0 if
 * the line is something else. */
static int parse_cmt(char *s, TxComment *c)
{
    char *p, *q;
    i32 v[3];
    int i, k;

    for (i = 0; i < 3; i++) {
        k = gus_atoi(s, &v[i]);
        if (k == 0 || v[i] < 0 || s[k] != ' ')
            return 0;
        s += k + 1;
        if (i != 1)
            continue;
        if (strncmp(s, "open ", 5) != 0 && strncmp(s, "done ", 5) != 0)
            return 0;
        c->flags = (u8)(*s == 'd' ? TXC_DONE : 0);
        s += 5;
    }
    if (v[0] < 1 || v[0] > 0xFFFFL || v[1] > 0xFFFFL)
        return 0;
    c->id = (u16)v[0];
    c->parent = (u16)v[1];
    c->time = (u32)v[2];
    c->author = s;
    for (; *s != '\t'; s++)
        if (*s == '\0')
            return 0;
    if (s - c->author > TXC_AUTHOR_MAX)
        return 0;
    *s++ = '\0';
    c->text = s;
    for (p = q = s; *p != '\0'; p++, q++) {
        *q = *p;
        if (*p != '\\')
            continue;
        if (strncmp(p, "\\n{}", 4) == 0) {
            *q = '\n';
            p += 3;
        } else if (p[1] == '\\' || p[1] == '{' || p[1] == '}') {
            *q = *++p;
        }
    }
    *q = '\0';
    return q - s <= TXC_TEXT_MAX && strchr(s, '\r') == NULL;
}

/* Takes "id link time author TAB text" apart, in place. Returns 0 if the line
 * is something else. */
static int parse_sug(char *s, TxComment *c)
{
    u32 v[3], x;
    int i;

    for (i = 0; i < 3; i++) {
        if (!gus_isdigit((u8)*s))
            return 0;
        for (x = 0; *s >= '0' && *s <= '9'; s++) {
            if (x > 0x7FFFFFFFUL / 10)
                return 0;
            x = (x << 3) + (x << 1) + (u32)(*s - '0');
        }
        if (*s++ != ' ')
            return 0;
        v[i] = x;
    }
    if (v[0] < 1 || v[0] > 0xFFFFUL || v[1] > 0xFFFFUL)
        return 0;
    c->id = (u16)v[0];
    c->parent = (u16)v[1];
    c->time = v[2];
    c->flags = TXC_SUG;
    c->author = s;
    for (; *s != '\t'; s++)
        if (*s == '\0')
            return 0;
    if (s - c->author > TXC_AUTHOR_MAX)
        return 0;
    *s++ = '\0';
    c->text = s;
    for (; *s != '\0'; s++)
        if (*s < ' ' || *s == '\\')
            return 0;
    return s - c->text <= TXC_TEXT_MAX;
}

/* Reads the number at *pp, of at most max digits, and the space behind it.
 * Returns 0 if there is something else, or 2000000000 or more. */
static int quick_num(const u8 **pp, int max, u32 *v)
{
    static const u16 ten[4] = { 1, 10, 100, 1000 };
    const u8 *p = *pp;
    u32 x = 0;
    u16 four, d;
    int n = 0, k;

    for (;;) {
        four = 0;
        for (k = 0; k < 4 && (d = (u16)(*p - '0')) <= 9; k++) {
            four = (u16)((four << 3) + (four << 1) + d);
            p++;
        }
        n += k;
        if (k < 4)
            break;
        /* At the first four x is 0, at the second it has four digits. */
        x = n == 4 ? four : (u32)(u16)x * 10000 + four;
        if (n > 8)
            return 0;
    }
    if (n == 0 || n > max || *p != ' ' || (n == 10 && **pp != '1'))
        return 0;
    *v = n < 4 ? four : k == 0 ? x
        : n < 8 ? (u32)(u16)x * ten[k] + four : x * ten[k] + four;
    *pp = p + 1;
    return 1;
}

/* Reads lines about suggestions that lie in the buffer as a whole and are as
 * they should be. Returns how many. Most have the author and text of one just
 * before. */
static int quick_sugs(Loader *l)
{
    u8 *const line = l->line;
    TxComment c;
    const u8 *p, *q, *end = l->r->data + l->r->len;
    u32 id, link, time;
    u16 m;
    int n;

    for (n = 0; ; n++) {
        p = l->r->data + l->r->pos;
        if (end - p < 5 || p[0] != '@' || p[1] != 's' || p[2] != 'g' ||
            p[3] != ' ')
            return n;
        q = p + 4;
        if (end - p > SAME_CAP &&
            quick_num(&q, 5, &id) && quick_num(&q, 5, &link) &&
            quick_num(&q, 10, &time) && id - 1 < 0xFFFF && link <= 0xFFFF) {
            q = tx_cmts_load_same(l->b.d, (u16)id, (u16)link, time, q);
            if (q != NULL) {
                l->r->pos = (u16)(q - l->r->data);
                continue;
            }
        }
        q = tx_scan_byte(p, end, '\n');
        if (q == end || q - p >= (int)LINE_CAP)
            return n;
        p += 4;
        m = (u16)(q - p);
        memcpy(line, p, m);
        line[m] = '\0';
        if (m > 0 && line[m - 1] == '\r')
            line[--m] = '\0';
        if (!parse_sug((char *)line, &c) ||
            tx_cmts_load(l->b.d, &c) != GE_OK)
            return n;               /* read_cmt will tell why */
        l->r->pos = (u16)(q + 1 - l->r->data);
    }
}

/* Reads the rest of a line that starts with "@cm " or "@sg ". One that is not
 * about a comment or suggestion becomes a paragraph of that style. */
static int read_cmt(Loader *l, int sug)
{
    char *s = (char *)mem_palloc(2 * CMT_CAP);
    TxComment c;
    u16 n = 0, i;
    int rc, all = 0, id;

    if (s == NULL)
        return GE_NOMEM;
    rc = tx_line_read(l->r, (u8 *)s, CMT_CAP - 1, &n);
    if (rc >= 0) {
        s[n] = '\0';
        /* The parser works in place: on a copy. */
        memcpy(s + CMT_CAP, s, (u16)(n + 1));
        all = rc == 1;
        rc = GE_OK;
        if (all && strlen(s) == n &&
            (sug ? parse_sug(s + CMT_CAP, &c) : parse_cmt(s + CMT_CAP, &c)))
            rc = tx_cmts_load(l->b.d, &c);
        else
            rc = GE_EXISTS;
    } else if (rc == GE_EOF) {
        rc = GE_EXISTS;             /* an empty paragraph */
        all = 1;
    }
    if (rc == GE_EXISTS) {
        id = tx_style_id(l->b.d, sug ? "sg" : "cm", 1);
        rc = id < 0 ? id : GE_OK;
        while (rc == GE_OK) {
            for (i = 0; i < n; i++)
                feed(l, (u8)s[i]);
            if (all)
                break;
            rc = tx_line_read(l->r, (u8 *)s, CMT_CAP - 1, &n);
            all = rc == 1 || rc == GE_EOF;
            if (rc == 0 || rc == 1 || rc == GE_EOF)
                rc = GE_OK;
        }
        end_text(l);
        tx_bld_mark(&l->b, (u16)(GUS_MAX(id, 0) | l->sugs));
    }
    mem_pfree(s);
    return rc != GE_OK ? rc : l->b.rc;
}

/* Reads paragraph lines, at least one; there is at least a character. */
static int read_paras(Loader *l)
{
    const u8 *p;
    i32 attr = TXS_P;
    u16 pattr;
    int eol = 0, within = quick_paras(l, &pattr, &eol);

    l->tail = l->first = 0;     /* there was neither a note nor a field */
    l->empty = 0;
    if (within) {
        attr = pattr;
    } else if (!MORE(l->r)) {
        return GE_OK;
    } else if (*(p = l->r->data + l->r->pos) == '@') {
        if (quick_sugs(l) > 0)
            return GE_OK;
        attr = known_prefix(l, p);
        if (attr < 0)
            attr = read_prefix(l);
        if (attr == GE_FORMAT) {
            /* Not a tag: lenient, the line is text. */
            put_as(l, l->prefix, l->nprefix, 0);
            attr = TXS_P;
        } else if (attr >= CMT_LINE) {
            return read_cmt(l, attr == SUG_LINE);
        } else if (attr < 0) {
            return (int)attr;
        }
    }
    while (!eol && MORE(l->r)) {
        p = l->r->data + l->r->pos;
        p = take_text(l, p, l->r->data + l->r->len, &eol);
        l->r->pos = (u16)(p - l->r->data);
    }
    end_text(l);
    tx_bld_mark(&l->b, MARK_ATTR((u16)attr, l->sugs));
    return l->b.rc;
}

static int load(Loader *l, TxDoc **out, const char *kind)
{
    IoRd *const r = l->r;
    int rc = read_first(l, kind);

    if (rc != GE_OK)
        return rc;
    rc = tx_bld_begin(&l->b);
    if (rc != GE_OK)
        return rc;
    begin_chars(l);
    while (rc == GE_OK && io_peek(r) == '%') {
        rc = read_line(l);
        if (rc == GE_OK && strcmp((const char *)l->line, utf8_line) != 0)
            rc = read_prop(l);
    }
    while (rc == GE_OK && MORE(r))
        rc = read_paras(l);
    if (rc == GE_OK)
        rc = io_rd_err(r);
    rc = tx_bld_end(&l->b, rc, out);
#ifndef TX_WORDS
    if (rc == GE_OK && (r->chars & 3))
        (*out)->text->high = r->high;
#endif
    return rc;
}

int tx_gw_load_as(TxDoc **out, IoRd *r, const char *kind)
{
    Loader *const l = (Loader *)mem_pcalloc(sizeof *l);
    int rc;

    *out = NULL;
    if (l == NULL)
        return GE_NOMEM;
    l->r = r;
    l->indexed = 0xFFFFFFFFUL;
#ifdef TX_WORDS
    reading = l;
#endif
    rc = load(l, out, kind);
#ifdef TX_WORDS
    r->look = NULL;
#endif
    mem_pfree(l);
    return rc;
}

/* ================= writing ================= */

/* What a paragraph line with an attribute starts with. */
#define PREFIXES 8          /* a power of 2 */
typedef struct Prefix {
    char text[TXS_NAME_MAX + 16];       /* "@tag:flags" */
    u16 len;                            /* 0 = not made yet */
    u16 pattr;
} Prefix;

typedef struct Saver {
    TxWalk k;
    IoWr *w;
    Prefix prefix[PREFIXES];    /* by the low bits of the style */
    u16 open;               /* marks open now */
    u16 before;             /* attribute of the text before, 0: none here */
    u32 checked;            /* raw text is checked up to here, */
    u8 verbatim;            /* and may be written as it is */
    u8 named;               /* the last mark has a name and no braces */
    u8 last;                /* last byte written */
    TxCmts *cmts;           /* NULL: none */
    const u16 *order;       /* the ends of ranges still to be written: this */
    u16 norder;             /* many, */
    u32 next;               /* the next at this place, 0xFFFFFFFF: nowhere */
    u16 nins, ndel;         /* ranges of suggestions open now */
} Saver;

/* Not from the heap: a document must be saved when memory is full, too. */
static Saver sv;

/* Closes and opens marks so that exactly those of `want` are open. */
static void set_marks(u16 want)
{
    u16 diff = (u16)(sv.open ^ want), keep, bit;
    char buf[8 * MARKS], *q = buf;
    const char *name;
    int i;

    if (diff == 0)
        return;
    keep = (u16)((diff & (0U - diff)) - 1);     /* marks outside of it stay */
    for (bit = (u16)(sv.open & ~keep); bit != 0; bit &= (u16)(bit - 1))
        *q++ = '}';
    want &= (u16)~keep;
    for (i = 0; want != 0; i++, want >>= 1) {
        if (!(want & 1))
            continue;
        *q++ = '\\';
        for (name = mark_name[i]; *name != '\0'; name++)
            *q++ = *name;
        *q++ = '{';
    }
    tx_put(sv.w, (const u8 *)buf, (u16)(q - buf));
    want = (u16)(sv.open ^ diff);
    sv.open = want;
    sv.named = 0;
    sv.last = '}';
}

/* A mark around nothing. It separates what would be read as one thing: a
 * name and the letters after it, or a CR at the end of a paragraph and the
 * line end. */
static void put_nothing(void)
{
    io_write(sv.w, "\\b{}", 4);
    sv.named = 0;
    sv.last = '}';
}

/* ---- comments ---- */

/* Where the next end of a range is. */
static void next_anchor(void)
{
    const TxCmt *x;

    sv.next = 0xFFFFFFFFUL;
    if (sv.norder > 0) {
        x = &sv.cmts->c[*sv.order >> 1];
        sv.next = *sv.order & 1 ? x->to : x->from;
    }
}

/* Counts the ranges of suggestions that are open behind entry e of the
 * order. */
static void count_open(u16 e, u16 *nins, u16 *ndel)
{
    const TxCmt *x = &sv.cmts->c[e >> 1];
    const int step = e & 1 ? -1 : 1;

    if (x->from == x->to)
        return;
    if (x->flags & TXC_INS)
        *nins = (u16)(*nins + step);
    else if (x->flags & TXC_DEL)
        *ndel = (u16)(*ndel + step);
}

/* Writes the ends of ranges up to pos, first those of ranges that started
 * before. */
static void put_anchors(u32 pos)
{
    const TxCmt *x;
    const char *name;
    u16 e;

    /* Ends of suggestions are not to lie inside of their marks. */
    if (sv.cmts->nsug > 0)
        set_marks((u16)(sv.open & (*sv.k.p == '\n' ? 0 : sv.k.attr)));
    while (sv.next <= pos) {
        e = *sv.order++;
        sv.norder--;
        x = &sv.cmts->c[e >> 1];
        name = x->flags & TXC_INS ? "si" : x->flags & TXC_DEL ? "sd"
             : x->flags & TXC_FMT ? "sf" : "cs";
        if (!(e & 1))
            io_printf(sv.w, "\\%s{%u}", name, (unsigned)x->id);
        if ((e & 1) || x->from == x->to)
            io_printf(sv.w, "\\%s{%u}", x->flags & TXC_SUG ? "se" : "ce",
                      (unsigned)x->id);
        count_open(e, &sv.nins, &sv.ndel);
        next_anchor();
    }
    sv.named = 0;
    sv.last = '}';
}

/* The attribute of the mark at `at` as a line shows it: whether the mark is
 * suggested follows from the ranges it is in, except in rare cases. */
static u16 line_attr(u16 pattr, u32 at)
{
    const u16 *e = sv.order, *end = e + sv.norder;
    const TxCmt *x;
    u16 nins = sv.nins, ndel = sv.ndel, out = (u16)(pattr & TXP_MASK);

    for (; e < end; e++) {
        x = &sv.cmts->c[*e >> 1];
        if ((*e & 1 ? x->to : x->from) > at)
            break;
        count_open(*e, &nins, &ndel);
    }
    if ((nins > 0) != ((pattr & TXP_SUG_INS) != 0))
        out |= NOT_INS;
    if ((ndel > 0) != ((pattr & TXP_SUG_DEL) != 0))
        out |= NOT_DEL;
    return out;
}

/* Writes the lines that hold the comments, after the text: from number i on
 * until the stream has `until` bytes. Returns the number of the next one, -1:
 * there is none. */
static int put_cmts(const TxDoc *d, int crlf, int i, u32 until)
{
    TxComment c;
    const char *s;

    for (; tx_cmt_get(d, i, &c) == GE_OK; i++) {
        if (io_wr_tell(sv.w) >= until)
            return i;
        if (c.flags & TXC_SUG) {
            if (c.from == c.to && !TX_IMPL(d)->shared)
                continue;
            io_printf(sv.w, "@sg %u %u %lu %s\t", (unsigned)c.id,
                      (unsigned)c.parent, (unsigned long)c.time, c.author);
            if (c.from == c.to)
                io_putc(sv.w, TX_VOID);
            io_puts(sv.w, c.text);
            tx_put_eol(sv.w, crlf);
            continue;
        }
        io_printf(sv.w, "@cm %u %u %s %lu %s\t", (unsigned)c.id,
                  (unsigned)c.parent, c.flags & TXC_DONE ? "done" : "open",
                  (unsigned long)c.time, c.author);
        for (s = c.text; *s != '\0'; s++) {
            if (*s == '\n') {
                io_puts(sv.w, "\\n{}");
                continue;
            }
            if (*s == '\\' || *s == '{' || *s == '}')
                io_putc(sv.w, '\\');
            io_putc(sv.w, (u8)*s);
        }
        tx_put_eol(sv.w, crlf);
    }
    return -1;
}

/* Finds how far the raw text at the walker reaches and whether it consists
 * of nothing but unknown marks, as a reader would find them. Raw text that
 * was edited may not; it is then written as ordinary text. */
static void check_raw(void)
{
    u8 buf[64];
    const TxStore *t = sv.k.t;
    u32 pos = sv.k.pos, depth = 0;
    u16 i, n, attr, first = (u16)(sv.k.attr & ~TXA_FIRST);
    u8 name[NAME_CAP], nname = 0, c;
    int state = S_TEXT, ok = 1;

    tx_walk_drop(&sv.k);
    while ((n = tx_run(t, pos, buf, sizeof buf, &attr)) > 0 &&
           (pos == sv.k.pos ? (u16)(attr & ~TXA_FIRST) : attr) == first &&
           buf[0] != '\n') {
        for (i = 0; i < n && ok; i++) {
            c = buf[i];
            switch (state) {
            case S_SLASH:
                if (gus_isalpha(c)) {
                    state = S_NAME;
                    name[0] = c;
                    nname = 1;
                } else {
                    state = S_TEXT;
                    ok = c != '\\' && c != '{' && c != '}';
                }
                break;
            case S_RAW:
                if (c == '\\')
                    state = S_RAWESC;
                else if (c == '{')
                    depth++;
                else if (c == '}' && --depth == 0)
                    state = S_TEXT;
                break;
            case S_RAWESC:
                state = S_RAW;
                break;
            case S_NAME:
                if (gus_isalpha(c)) {
                    if (nname < NAME_CAP)
                        name[nname++] = c;
                    break;
                }
                if (c == '{') {
                    ok = nname == NAME_CAP || known_mark(name, nname) == 0;
                    state = S_RAW;
                    depth = 1;
                    break;
                }
                /* fall through */
            default:
                ok = c == '\\';
                state = S_SLASH;
                break;
            }
        }
        pos += n;
    }
    sv.checked = pos;
    sv.verbatim = (u8)(ok && (state == S_TEXT || state == S_NAME));
    sv.named = 0;
}

/* Writes the text at the walker up to the paragraph mark or the next end of a
 * comment's range; the caller has made sure that there is some. */
static void put_text(void)
{
    const u8 *p, *q, *end;
    u16 n;
    int named = 0;

    if (sv.k.attr & TXA_RAW) {
        if (sv.k.pos >= sv.checked) {
            check_raw();
            (void)tx_walk_fill(&sv.k);
        }
        named = sv.verbatim;
    }
    if (sv.k.attr & TXA_FIRST) {
        n = (u16)((sv.k.attr & TXA_NOTE_1 ? TXA_NOTE | TXA_FIELD : 0) |
                  (sv.k.attr & TXA_FIELD_1 ? TXA_FIELD : 0));
        set_marks((u16)(sv.open & ~n));
        if (((sv.before & TXA_NOTE) && (sv.k.attr & TXA_NOTE_1)) ||
            ((sv.before & TXA_FIELD) && (sv.k.attr & TXA_FIELD_1)))
            put_nothing();
    }
    sv.before = sv.k.attr;
    set_marks((u16)(sv.k.attr & MARK_BITS));
    p = sv.k.p;
    end = p + (sv.k.attr & TXA_FIRST ? 1 : sv.k.n);
    if (named) {
        q = tx_scan_byte(p, end, '\n');
        tx_put(sv.w, p, (u16)(q - p));
        sv.last = q[-1];
        /* If it ends in a letter, that is the end of a mark's name. */
        sv.named = (u8)gus_isalpha(sv.last);
        tx_walk_take(&sv.k, (u16)(q - p));
        return;
    }
    if (sv.next - sv.k.pos < (u32)(end - p))
        end = p + (u16)(sv.next - sv.k.pos);
    if (sv.named && gus_isalpha(*p))
        put_nothing();
    sv.named = 0;
    q = p;
    if (sv.k.clean > sv.k.pos)
        q += GUS_MIN(sv.k.clean - sv.k.pos, (u32)(end - p));
    for (; q < end && (q = tx_scan_mark(q, end)) < end && *q != '\n'; q++) {
        if (*q == '\r')
            continue;
        tx_put(sv.w, p, (u16)(q - p));
        io_putc(sv.w, '\\');
        p = q;
    }
    tx_put(sv.w, p, (u16)(q - p));
    sv.last = q[-1];
    tx_walk_take(&sv.k, (u16)(q - sv.k.p));
}

/* Writes the start of a paragraph line. */
static void put_prefix(const TxDoc *d, u16 pattr)
{
    static const char align[4][3] = { "", ",l", ",c", ",r" };
    Prefix *x = &sv.prefix[pattr & (PREFIXES - 1)];
    const char *name;
    char *q = x->text;
    u16 n;

    if (x->len > 0 && x->pattr == pattr) {
        tx_put(sv.w, (const u8 *)q, x->len);
        return;
    }
    name = tx_style_name(d, pattr & TXP_STYLE);
    *q++ = '@';
    n = gus_strlcpy(q, name != NULL ? name : "p", TXS_NAME_MAX);
    gus_strlcat(q, align[(pattr & TXP_ALIGN) >> 8], TXS_NAME_MAX + 15);
    if (pattr & TXP_BREAK)
        gus_strlcat(q, ",pb", TXS_NAME_MAX + 15);
    if (pattr & TXP_KEEP)
        gus_strlcat(q, ",kn", TXS_NAME_MAX + 15);
    if (pattr & NOT_INS)
        gus_strlcat(q, ",xi", TXS_NAME_MAX + 15);
    if (pattr & NOT_DEL)
        gus_strlcat(q, ",xd", TXS_NAME_MAX + 15);
    if (q[n] == ',')
        q[n] = ':';
    x->len = (u16)strlen(x->text);
    x->pattr = pattr;
    tx_put(sv.w, (const u8 *)x->text, x->len);
}

/* Writes a property's value, which must stay on its line. */
static void put_value(const char *s)
{
    size_t n = strlen(s);

    while (n > 0 && s[n - 1] == '\r')
        n--;
    for (; n > 0; n--, s++)
        io_putc(sv.w, *s == '\n' ? ' ' : (u8)*s);
}

/* Looks for a character above 127 from pos on. */
static int text_has_high(TxStore *t, u32 pos)
{
    t->high_at = tx_find_high(t, pos);
    return t->high_at < t->len;
}

/* Whether the file needs more than ASCII. Most often the store knows that it
 * does not, or the character that was there last time still is, or nearly. */
static int has_high(const TxDoc *d)
{
    TxStore *t = d->text;
    TxComment c;
    u32 from;
    int i;

    if (!t->high)
        return 0;
    from = t->high_at > 200 ? t->high_at - 200 : 0;
    if (from >= t->len)
        from = 0;
    if (text_has_high(t, from))
        return 1;
    for (i = 0; tx_cmt_get(d, i, &c) == GE_OK; i++)
        if (tx_has_high(c.author) || (c.text != NULL && tx_has_high(c.text)))
            return 1;
    /* In front of the place, or nowhere. */
    return t->high = (u8)(from > 0 && text_has_high(t, 0));
}

static int props_high(const TxDoc *d)
{
    const char *value;
    int i;

    for (i = 0; tx_prop_key(d, i) != NULL; i++) {
        value = tx_prop_value(d, i);
        if (value != NULL && tx_has_high(value))
            return 1;
    }
    return 0;
}

static void put_header(const TxDoc *d, int crlf, const char *kind)
{
    const char *key, *value;
    int i;

    io_printf(sv.w, "%%gus %s 1", kind);
    tx_put_eol(sv.w, crlf);
    /* A stream into memory is for the clipboard: as it is. */
    if (sv.w->f >= 0 && (props_high(d) || has_high(d))) {
        io_puts(sv.w, utf8_line);
        tx_put_eol(sv.w, crlf);
        io_wr_chars(sv.w, CH_UTF8);
    }
    for (i = 0; (key = tx_prop_key(d, i)) != NULL; i++) {
        value = tx_prop_value(d, i);
        if (!is_raw_key(key) || value[0] != '%') {
            io_putc(sv.w, '%');
            io_puts(sv.w, key);
            if (*value != '\0')
                io_putc(sv.w, ' ');
        }
        put_value(value);
        tx_put_eol(sv.w, crlf);
    }
}

/* Gets ready to write what begins at pos, the start of a paragraph. */
static void save_from(const TxDoc *d, IoWr *w, u32 pos)
{
    memset(&sv, 0, sizeof sv);
    sv.w = w;
    if (tx_cmt_count(d) > 0) {
        sv.cmts = TX_IMPL(d)->cmts;
        sv.order = tx_cmts_order(sv.cmts, &sv.norder, TX_IMPL(d)->shared);
    }
    for (next_anchor(); sv.next < pos; next_anchor()) {
        count_open(*sv.order++, &sv.nins, &sv.ndel);
        sv.norder--;
    }
    tx_walk_begin(&sv.k, d->text);
    sv.k.pos = pos;
}

/* Writes the paragraph at the walker. */
static void put_para(const TxDoc *d, int crlf)
{
    u16 pattr = tx_walk_pattr(&sv.k);

    if (tx_sug_count(d) > 0 || (pattr & TXP_SUG))
        pattr = line_attr(pattr, sv.k.mark);
    (void)tx_walk_fill(&sv.k);
    put_prefix(d, pattr);
    sv.last = 0;
    sv.before = 0;
    if (*sv.k.p != '\n' || sv.next <= sv.k.pos)
        io_putc(sv.w, ' ');
    for (;;) {
        /* Not inside of an unknown mark, though: after it. */
        if (sv.next <= sv.k.pos &&
            (sv.k.pos >= sv.checked || !sv.verbatim))
            put_anchors(sv.k.pos);
        if (*sv.k.p == '\n')
            break;
        put_text();
        (void)tx_walk_fill(&sv.k);
    }
    set_marks(0);
    if (sv.last == '\r')
        put_nothing();
    tx_put_eol(sv.w, crlf);
    sv.named = 0;
    tx_walk_take(&sv.k, 1);
}

int tx_gw_save_as(const TxDoc *d, IoWr *w, int crlf, const char *kind)
{
    save_from(d, w, 0);
    put_header(d, crlf, kind);
    while (io_wr_err(w) == GE_OK && tx_walk_fill(&sv.k))
        put_para(d, crlf);
    tx_walk_drop(&sv.k);
    (void)put_cmts(d, crlf, 0, 0xFFFFFFFFUL);
    return io_flush(w);
}

int tx_gw_step(const TxDoc *d, TxGwStep *s, IoWr *w, u16 bytes,
               const char *kind)
{
    const u32 until = io_wr_tell(w) + bytes;
    int more = 1;

    save_from(d, w, s->pos);
    if (!s->started)
        put_header(d, s->crlf, kind);
    s->started = 1;
    if (s->cmt == 0) {
        while (io_wr_err(w) == GE_OK && io_wr_tell(w) < until &&
               (more = tx_walk_fill(&sv.k)) != 0)
            put_para(d, s->crlf);
        s->pos = sv.k.pos;
        tx_walk_drop(&sv.k);
        if (more)
            return io_wr_err(w) == GE_OK ? GE_BUSY : io_wr_err(w);
        s->cmt = 1;
    }
    s->cmt = (i16)(put_cmts(d, s->crlf, s->cmt - 1, until) + 1);
    if (s->cmt > 0)
        return GE_BUSY;
    return io_wr_err(w);
}

int tx_gw_load(TxDoc **out, IoRd *r)
{
    return tx_gw_load_as(out, r, "write");
}

int tx_gw_save(const TxDoc *d, IoWr *w, int crlf)
{
    return tx_gw_save_as(d, w, crlf, "write");
}
