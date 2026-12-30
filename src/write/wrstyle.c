/* wrstyle.c -- the style checker (WR-28): what the Unix programs style and
 * diction tell about a text, for English. A sentence ends with . ! or ? in
 * front of a space, but not behind a single letter or an abbreviation, nor if a
 * small letter follows; or with its paragraph. Headings, tables and code are
 * not looked at. */
#include "wr_int.h"
#include <string.h>

/* ================= words that are known =================
 * Between blanks; read by index, see WR_CODE. */
#define LIST_BE 0
#define LIST_SHORT 1
#define LIST_PAST 2             /* and 3 */
#define LISTS 4
static const char WR_CODE be[] = " am is are was were be been being ";
static const char WR_CODE abbr[] =
    " mr mrs ms dr st prof rev hon jr sr vs etc cf fig figs no nos vol pp "
    "ed eds inc ltd co corp approx dept est max min tel ext ";
static const char WR_CODE past1[] =
    " awoken beaten become begun bent bitten blown born borne bought bound "
    "broken brought built burnt cast caught chosen come cut dealt done drawn "
    "driven drunk eaten fallen fed felt flown forbidden forgiven forgotten "
    "found frozen given gone grown heard held hidden hit hung hurt kept known "
    "laid led left lent let lit lost made ";
static const char WR_CODE past2[] =
    " meant met mistaken overcome overdone paid proven put read ridden risen "
    "run said seen sent set sewn shaken shed shot shown shrunk shut sold "
    "sought spent spoken spread stolen struck stuck sung sunk swept sworn "
    "taken taught thought thrown told torn understood undertaken upset "
    "withdrawn withheld won worn woven written ";

static char list_char(int list, u16 i)
{
    switch (list) {
    case LIST_BE: return be[i];
    case LIST_SHORT: return abbr[i];
    case LIST_PAST: return past1[i];
    default: return past2[i];
    }
}

static int in_list(int list, const char *word)
{
    u16 i = 0, k;
    char c = 1;

    while (c != 0) {            /* i is at a blank */
        i++;
        for (k = 0; (c = list_char(list, (u16)(i + k))) != 0 && c != ' ' &&
             c == word[k]; k++)
            ;
        if (c == ' ' && word[k] == 0)
            return 1;
        for (i = (u16)(i + k); (c = list_char(list, i)) != 0 && c != ' ';
             i++)
            ;
    }
    return 0;
}

/* ================= reading words ================= */

#define AHEAD 160U
#define WORD 32

typedef struct Word {
    u32 pos;
    u16 len;                    /* in the text */
    u8 stop;                    /* the sentence ends behind it: the sign, '\n'
                                 * at the end of a paragraph without one */
    char s[WORD];               /* small letters, cut */
} Word;

typedef struct Reader {
    const TxDoc *tx;
    u32 pos, to;
    u32 at;                     /* what is in buf */
    u16 n;
    u8 buf[AHEAD];
} Reader;

static void reader_at(Reader *r, const TxDoc *tx, u32 pos, u32 to)
{
    r->tx = tx;
    r->pos = pos;
    r->to = to;
    r->at = 0;
    r->n = 0;
}

/* The character at pos; 0 behind the end. */
static u8 look(Reader *r, u32 pos)
{
    if (pos >= r->to)
        return 0;
    if (pos < r->at || pos >= r->at + r->n) {
        r->at = pos;
        r->n = tx_read(r->tx->text, pos, r->buf,
                       (u16)GUS_MIN(r->to - pos, (u32)AHEAD));
        if (r->n == 0)
            return 0;
    }
    return r->buf[(u16)(pos - r->at)];
}

static int is_word(u8 c)
{
    return gus_isalnum(c) || c >= 0xC0;
}

/* 1 for prose: no heading, table or code. */
static int is_prose(const Reader *r, u32 pos)
{
    const u16 id = tx_para_attr(r->tx->text, pos) & TXP_STYLE;

    return !((id >= TXS_H1 && id <= TXS_H4) || id == TXS_CODE ||
             id == TXS_CAPTION || id == TXS_TITLE || WR_IS_ROW(id) ||
             (id >= TXS_USER && (wr_para_is(r->tx, pos, "chapter") ||
                                 wr_para_is(r->tx, pos, "table") ||
                                 wr_para_is(r->tx, pos, "object"))));
}

/* 1 for text that is not the author's prose, or that is to go. */
static int is_other(const Reader *r, u32 pos)
{
    return (tx_attr(r->tx->text, pos) &
            (TXA_FIELD | TXA_RAW | TXA_SUG_DEL | TXA_MONO)) != 0;
}

/* Sets w->stop from what follows the word. */
static void look_behind(Reader *r, Word *w)
{
    u32 p = w->pos + w->len;
    u8 c = look(r, p), sign = 0;

    w->stop = 0;
    for (; c != 0 && c != ' ' && c != '\t' && c != '\n' && !is_word(c);
         c = look(r, ++p))
        if (c == '.' || c == '!' || c == '?')
            sign = c;
    if (is_word(c))
        return;                 /* "e.g." goes on */
    while (c == ' ' || c == '\t')
        c = look(r, ++p);
    if (c == '\n' || c == 0)
        w->stop = (u8)(sign ? sign : '\n');
    else if (sign == '.' && ((w->len == 1 && w->s[0] != 'i') ||
                             gus_islower(c) || in_list(LIST_SHORT, w->s)))
        w->stop = 0;
    else
        w->stop = sign;
}

/* The next word of prose. 0: there is none. */
static int next_word(Reader *r, Word *w)
{
    u8 c;
    u16 k = 0;

    for (;;) {
        c = look(r, r->pos);
        if (c == 0)
            return 0;
        if (is_word(c)) {
            /* The first word of a paragraph decides about all of it. */
            if (!is_prose(r, r->pos)) {
                r->pos = tx_para_end(r->tx->text, r->pos) + 1;
                continue;
            }
            if (!is_other(r, r->pos))
                break;
        }
        r->pos++;
    }
    w->pos = r->pos;
    for (;;) {
        if (k < WORD - 1)
            w->s[k++] = (char)gus_tolower(c);
        c = look(r, ++r->pos);
        if (!is_word(c) && !((c == '\'' || c == '-') &&
                             is_word(look(r, r->pos + 1))))
            break;
    }
    w->s[k] = 0;
    w->len = (u16)(r->pos - w->pos);
    look_behind(r, w);
    return 1;
}

/* ================= about one word ================= */

static int is_vowel(char c)
{
    return c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u' ||
           c == 'y';
}

/* Syllables: groups of vowels, but not an e at the end. */
static u16 sounds(const char *s)
{
    u16 n = 0;
    int was = 0;
    const char *p;

    for (p = s; *p; p++) {
        if (is_vowel(*p) && !was)
            n++;
        was = is_vowel(*p);
    }
    if (n > 1 && p - s > 2 && p[-1] == 'e' && !is_vowel(p[-2]) &&
        p[-2] != 'l')
        n--;
    return (u16)GUS_MAX(n, 1);
}

static int ends_in(const char *s, const char *with)
{
    const u16 n = (u16)strlen(s), k = (u16)strlen(with);

    return n > k + 1 && strcmp(s + n - k, with) == 0;
}

/* "written", "asked". */
static int is_past(const char *s)
{
    return (ends_in(s, "ed") && strcmp(s, "need") != 0 &&
            strcmp(s, "indeed") != 0 && strcmp(s, "hundred") != 0) ||
           in_list(LIST_PAST, s) || in_list(LIST_PAST + 1, s);
}

/* If w is a form of "be", whether the next words make a passive of it: "is
 * often not given". *end: behind that. */
static int is_passive(const Reader *r, const Word *w, u32 *end)
{
    Reader *q;
    Word n;
    int i, yes = 0;

    if (w->stop || !in_list(LIST_BE, w->s))
        return 0;
    q = (Reader *)mem_palloc(sizeof *q);
    if (q == NULL)
        return 0;
    reader_at(q, r->tx, w->pos + w->len, r->to);
    for (i = 0; i < 4 && next_word(q, &n); i++) {
        if (is_past(n.s)) {
            *end = n.pos + n.len;
            yes = strcmp(n.s, "been") != 0;
            if (yes)
                break;
        }
        if (n.stop || (strcmp(n.s, "not") != 0 && strcmp(n.s, "being") != 0 &&
                       strcmp(n.s, "been") != 0 && strcmp(n.s, "often") != 0 &&
                       strcmp(n.s, "also") != 0 && !ends_in(n.s, "ly")))
            break;
    }
    mem_pfree(q);
    return yes;
}

/* ================= measures ================= */

static void end_sentence(WrStyle *m, u16 len, int question)
{
    if (len == 0)
        return;
    m->sentences++;
    m->questions += question != 0;
    m->longest = GUS_MAX(m->longest, len);
    m->shortest = m->sentences == 1 ? len : GUS_MIN(m->shortest, len);
    m->of_length[GUS_MIN(len, WR_ST_LENGTHS) - 1]++;
}

int wr_style_measure(const TxDoc *tx, u32 from, u32 to, WrStyle *m,
                     int (*fn)(u16 permille))
{
    const u32 per = (to - from) / 1000 + 1;
    Reader *r = (Reader *)mem_palloc(sizeof *r);
    Word w;
    u32 end, told = 0;
    u16 len = 0, k, looks = 0, n;
    int rc = GE_OK;

    memset(m, 0, sizeof *m);
    if (r == NULL)
        return GE_NOMEM;
    reader_at(r, tx, from, to);
    while (rc == GE_OK && next_word(r, &w)) {
        if (fn != NULL && (++looks & 63) == 0)
            rc = fn((u16)GUS_MIN((w.pos - from) / per, 1000));
        m->words++;
        len++;
        n = 0;
        for (k = 0; w.s[k]; k++)
            n += is_word((u8)w.s[k]);
        m->letters += n;
        m->big += n > 6;
        k = sounds(w.s);
        m->sounds += k;
        m->hard += k > 2;
        m->nouns += ends_in(w.s, "tion") || ends_in(w.s, "ment") ||
                    ends_in(w.s, "ence") || ends_in(w.s, "ance");
        m->be += in_list(LIST_BE, w.s);
        if (w.pos >= told && is_passive(r, &w, &end)) {
            m->passives++;      /* "is being built" is one */
            told = end;
        }
        if (w.stop) {
            end_sentence(m, len, w.stop == '?');
            len = 0;
        }
        /* The paragraph ends if only signs are left in it. */
        for (end = r->pos; look(r, end) != 0 && look(r, end) != '\n' &&
             !is_word(look(r, end)); end++)
            ;
        m->paras += look(r, end) == '\n' || look(r, end) == 0;
    }
    end_sentence(m, len, 0);
    mem_pfree(r);
    return rc;
}

/* a / b in hundredths. */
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

/* The square root of v, both in hundredths (v up to 100000). */
static i32 root(i32 v)
{
    i32 r = 0, bit;

    v *= 100;
    for (bit = 4096; bit > 0; bit >>= 1)
        if ((r + bit) * (r + bit) <= v)
            r += bit;
    return r;
}

i32 wr_style_value(const WrStyle *m, int what)
{
    const i32 len = ratio(m->words, m->sentences);
    const i32 snd = ratio(m->sounds, m->words);
    const i32 let = ratio(m->letters, m->words);
    const i32 hard = ratio(m->hard, m->words);
    const i32 mean = (len + 50) / 100;
    u32 n = 0;
    i32 i;

    switch (what) {             /* in tenths */
    case WR_SV_KINCAID:
        return (1180L * snd + 39L * len - 155900L) / 1000;
    case WR_SV_ARI:
        return (471L * let + 50L * len - 214300L) / 1000;
    case WR_SV_COLEMAN:
        return (588L * let - 2960L * ratio(m->sentences, m->words) -
                158000L) / 1000;
    case WR_SV_FLESCH:
        return (2068350L - 8460L * snd - 10150L * len / 100) / 1000;
    case WR_SV_FOG:
        return (len + hard * 100) * 4 / 100;
    case WR_SV_LIX:
        return (len + ratio(m->big, m->words) * 100) / 10;
    case WR_SV_SMOG:
        return (root(ratio(m->hard * 30, m->sentences)) + 300) / 10;
    case WR_SV_WORDLEN: return let / 10;
    case WR_SV_SOUNDS: return snd / 10;
    case WR_SV_SENTLEN: return len / 10;
    case WR_SV_SHORT:           /* percent */
    case WR_SV_LONG:
        for (i = 1; i <= WR_ST_LENGTHS; i++)
            if (what == WR_SV_SHORT ? i <= mean - 5 : i >= mean + 10)
                n += m->of_length[(u16)i - 1];
        return ratio(n, m->sentences) * 10;
    case WR_SV_QUESTIONS: return ratio(m->questions, m->sentences) * 10;
    case WR_SV_PASSIVES: return ratio(m->passives, m->sentences) * 10;
    case WR_SV_BE: return ratio(m->be, m->words) * 10;
    case WR_SV_NOUNS: return ratio(m->nouns, m->words) * 10;
    }
    return 0;
}

/* ================= phrases ================= */

#define PHRASES 1000
#define LETTERS 27              /* a .. z and others */

static struct {
    char *text;                 /* the files, lines ended by 0 */
    u16 *next;                  /* chains by first letter: number + 1 */
    u16 *at;
    u16 n, size;
    u16 head[LETTERS];
} ph;

#define PH_BYTES 24000U

static u16 letter_of(u8 c)
{
    c = (u8)gus_tolower(c);
    return (u16)(c >= 'a' && c <= 'z' ? c - 'a' : LETTERS - 1);
}

void wr_style_end(void)
{
    mem_pfree(ph.text);
    mem_pfree(ph.next);
    mem_pfree(ph.at);
    memset(&ph, 0, sizeof ph);
}

/* Reads "phrase<TAB>suggestion" lines. */
static int read_phrases(const char *path)
{
    OsFile f = os_open(path, OS_RD);
    i16 n;
    u16 i, k, c;

    if (f < 0)
        return (int)f;
    n = os_read(f, ph.text + ph.size, (u16)(PH_BYTES - 1 - ph.size));
    os_close(f);
    if (n < 0)
        return (int)n;
    i = ph.size;
    ph.size = (u16)(ph.size + n);
    ph.text[ph.size++] = '\n';
    while (i < ph.size) {
        for (k = i; ph.text[k] != '\n'; k++)
            ;
        if (k > i && ph.text[k - 1] == '\r')
            ph.text[k - 1] = 0;
        ph.text[k] = 0;
        if (ph.text[i] != '#' && strchr(ph.text + i, '\t') != NULL &&
            ph.n < PHRASES) {
            c = letter_of((u8)ph.text[i]);
            ph.at[ph.n] = i;
            ph.next[ph.n] = ph.head[c];
            ph.head[c] = ++ph.n;
        }
        i = (u16)(k + 1);
    }
    return GE_OK;
}

static int join_name(char *path, int (*dir)(char *, u16), const char *name)
{
    char d[GUS_PATH_MAX];
    int rc = dir(d, sizeof d);

    return rc != GE_OK ? rc : os_path_join(path, GUS_PATH_MAX, d, name);
}

int wr_style_begin(void)
{
    char path[GUS_PATH_MAX];
    int rc;

    wr_style_end();
    ph.text = (char *)mem_palloc(PH_BYTES);
    ph.next = (u16 *)mem_palloc((u16)(PHRASES * sizeof(u16)));
    ph.at = (u16 *)mem_palloc((u16)(PHRASES * sizeof(u16)));
    rc = ph.text == NULL || ph.next == NULL || ph.at == NULL
        ? GE_NOMEM : join_name(path, os_dir_lib, "english.phr");
    if (rc == GE_OK)
        rc = read_phrases(path);
    /* The user's own are welcome but not needed. */
    if (rc == GE_OK && join_name(path, os_dir_config, "personal.phr") ==
        GE_OK)
        (void)read_phrases(path);
    if (rc == GE_NOMEM)
        wr_style_end();
    return rc;
}

/* Length in the text of the phrase p at pos, 0 if it is not there. Blanks
 * stand for any number of them. */
static u16 match(Reader *r, u32 pos, const char *p)
{
    u32 q = pos;
    u8 c;

    for (; *p != '\t'; p++) {
        c = look(r, q);
        if (*p == ' ') {
            if (c != ' ')
                return 0;
            while (look(r, q) == ' ')
                q++;
            continue;
        }
        if (gus_tolower(c) != (u8)*p)
            return 0;
        q++;
    }
    return is_word(look(r, q)) && is_word((u8)p[-1]) ? 0 : (u16)(q - pos);
}

/* The longest phrase that begins with the word. */
static int find_phrase(Reader *r, const Word *w, WrRemark *f)
{
    u16 i = ph.text != NULL ? ph.head[letter_of((u8)w->s[0])] : 0, n;
    const char *s;

    f->to = w->pos;
    for (; i != 0; i = ph.next[i - 1]) {
        s = ph.text + ph.at[i - 1];
        n = match(r, w->pos, s);
        if (n > 0 && w->pos + n > f->to) {
            f->to = w->pos + n;
            f->kind = WR_SR_PHRASE;
            f->hint = strchr(s, '\t') + 1;
        }
    }
    return f->to > w->pos;
}

/* ================= remarks ================= */

/* Words in the sentence that begins with w; *end: behind the last. */
static u16 sentence_words(const Reader *r, const Word *w, u32 *end)
{
    Reader *q = (Reader *)mem_palloc(sizeof *q);
    Word n;
    u16 len = 0;

    if (q == NULL)
        return 0;
    reader_at(q, r->tx, w->pos, r->to);
    while (next_word(q, &n)) {
        len++;
        *end = n.pos + n.len;
        if (n.stop)
            break;
    }
    mem_pfree(q);
    return len;
}

/* What there is to say about word w; prev: the one before in the paragraph,
 * its len 0: none. begin: it begins a sentence. */
static int remark(Reader *r, const Word *w, const Word *prev, int begin,
                  const WrStyleLook *k, u32 from, WrRemark *f)
{
    f->from = w->pos;
    f->hint = "";
    /* A place that was dealt with is `from`: the same is not told twice. */
    if (begin && (k->kinds & WR_SR_LONG) && w->pos >= from) {
        f->words = sentence_words(r, w, &f->to);
        if (f->words > k->limit) {
            f->kind = WR_SR_LONG;
            return 1;
        }
    }
    if ((k->kinds & WR_SR_DOUBLE) && prev->len > 0 && !prev->stop &&
        prev->pos + prev->len >= from && strcmp(prev->s, w->s) == 0 &&
        gus_isalpha((u8)w->s[0]) && w->pos - prev->pos - prev->len < 3) {
        f->from = prev->pos;
        f->to = w->pos + w->len;
        f->kind = WR_SR_DOUBLE;
        return 1;
    }
    if (w->pos < from)
        return 0;
    if ((k->kinds & WR_SR_PHRASE) && find_phrase(r, w, f))
        return 1;
    if ((k->kinds & WR_SR_PASSIVE) && is_passive(r, w, &f->to)) {
        f->kind = WR_SR_PASSIVE;
        return 1;
    }
    return 0;
}

int wr_style_next(const TxDoc *tx, u32 *pos, u32 to, const WrStyleLook *k,
                  WrRemark *f, int (*fn)(u16 permille))
{
    Reader *r = (Reader *)mem_palloc(sizeof *r);
    Word w, prev;
    const u32 per = to / 1000 + 1;
    int begin = 1, rc = GE_NOTFOUND;
    u16 looks = 0;

    if (r == NULL)
        return GE_NOMEM;
    memset(&prev, 0, sizeof prev);
    reader_at(r, tx, tx_para_start(tx->text, *pos), to);
    while (next_word(r, &w)) {
        if (fn != NULL && (++looks & 63) == 0 &&
            fn((u16)GUS_MIN(w.pos / per, 1000)) != GE_OK) {
            rc = GE_CANCEL;
            break;
        }
        if (remark(r, &w, &prev, begin, k, *pos, f)) {
            /* Within a long sentence there can be more. */
            *pos = f->kind == WR_SR_LONG ? f->from + 1 : f->to;
            rc = GE_OK;
            break;
        }
        begin = w.stop != 0;
        prev = w;
    }
    mem_pfree(r);
    return rc;
}
