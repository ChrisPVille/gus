/* gusspell.c -- opening, checking words, the personal dictionary file. */
#include "guschar.h"
#include "sp_int.h"
#include "guscore.h"
#include "gusio.h"
#include "gusos.h"
#include <string.h>

#define PERSONAL_WORDS 1000
#define PERSONAL_BYTES 16384
#define IGNORED_WORDS 64
#define IGNORED_BYTES (IGNORED_WORDS * (2 + 1 + SP_WORD_MAX))
#define IO_BUF 512
#define NAME_LEN 24

SpList sp_personal;
static SpList ignored;
static char open_name[NAME_LEN];    /* empty while closed */

/* ---- words ---- */

static int is_letter(u8 c)
{
    return (u8)((c | 0x20) - 'a') < 26;
}

int sp_prepare(SpWord *w, const u8 *text, u16 n)
{
    u16 i;
    u8 c, caps = 0, lower = 0;

    if (n == 0 || n > SP_WORD_MAX || text[0] == '\'' || text[n - 1] == '\'')
        return 0;
    for (i = 0; i < n; i++) {
        c = text[i];
        if (is_letter(c)) {
            if (c & 0x20)
                lower = 1;
            else
                caps++;
            c |= 0x20;
        } else if (c != '\'' || text[i - 1] == '\'') {
            return 0;
        }
        w->low[i] = c;
    }
    memset(w->low + n, 0, SP_KEY);
    w->text = text;
    w->n = (u8)n;
    w->cls = caps == 0 ? SP_LOWER
             : caps == 1 && !(text[0] & 0x20) ? SP_CAP
             : !lower ? SP_UPPER : SP_MIXED;
    return 1;
}

/* Looks the word up everywhere. 1, 0 or a GE_* code. */
static int known(const SpWord *w)
{
    int r = spd_find(w);

    if (r == 1)
        spd_remember(w->text, w->n);
    if (r == 0)
        r = spl_find(&sp_personal, w) || spl_find(&ignored, w);
    return r;
}

/* CONTRACT NOTE: two things beyond gusspell.h. The possessive of a known
 * word is correct (the dictionary does not list possessives), and a name is
 * also correct in capitals ("LONDON"). While spelling is off, or if the
 * dictionary cannot be read, every word counts as correct. */
int sp_check(const u8 *word, u16 n)
{
    SpWord w;
    int r;

    if (!sp_is_open() || n < 2 || n > SP_WORD_MAX || spd_recall(word, n))
        return 1;
    if (!sp_prepare(&w, word, n))
        return 1;
    r = known(&w);
    if (r == 0 && w.low[n - 1] == 's' && w.low[n - 2] == '\'')
        r = n == 3 || (sp_prepare(&w, word, (u16)(n - 2)) && known(&w) != 0);
    return r != 0;
}

/* ---- finding words in text ---- */

#define LOOK 128            /* how far a token is examined either way */

/* Letters, and what makes a run of letters something else than a word. */
static int in_run(u8 c)
{
    return is_letter(c) || (c >= '0' && c <= '9') || c == '_' || c >= 128;
}

static int ends_token(u8 c)
{
    return c <= ' ' || strchr("()[]{}<>\",;|`", c) != NULL;
}

/* Is there an '@' or '/' in the token around text[s..e)? */
static int is_address(const u8 *text, u16 n, u16 s, u16 e)
{
    u16 lo = s > LOOK ? (u16)(s - LOOK) : 0;
    u16 hi = (u16)(n - e) > LOOK ? (u16)(e + LOOK) : n;

    while (s > lo && !ends_token(text[s - 1])) {
        s--;
        if (text[s] == '@' || text[s] == '/')
            return 1;
    }
    for (; e < hi && !ends_token(text[e]); e++)
        if (text[e] == '@' || text[e] == '/')
            return 1;
    return 0;
}

/* Does text[i] continue a run that began before it? */
static int is_inside(const u8 *text, u16 i)
{
    return i > 0 && (in_run(text[i - 1]) ||
                     (text[i - 1] == '\'' && i > 1 && in_run(text[i - 2])));
}

/* Is text[s..e) part of a tag like {u+0141}, or does one stand beside it? That
 * is a letter which the dictionary does not know. */
static int has_tag(const u8 *text, u16 n, u16 s, u16 e)
{
    u16 to;

    if (e + 3 <= n && memcmp(text + e, "{u+", 3) == 0)
        return 1;
    if (s == 0)
        return 0;
    if (text[s - 1] == '}')
        return ch_tag_in(text, n, (u16)(s - 1), &to) != s - 1;
    return (text[s - 1] == '{' || text[s - 1] == '+') &&
           ch_tag_in(text, n, s, &to) != s;
}

int sp_next_word(const u8 *text, u16 n, u16 from, u16 *start, u16 *len)
{
    u16 s, e = from;
    int skip;

    for (;;) {
        for (s = e; s < n && !in_run(text[s]); s++)
            ;
        if (s >= n)
            return 0;
        skip = is_inside(text, s) || (s > 0 && text[s - 1] == '\\');
        for (e = s; e < n; e++) {
            if (is_letter(text[e]))
                continue;
            if (in_run(text[e]))
                skip = 1;
            else if (text[e] != '\'' || e + 1 >= n || !in_run(text[e + 1]))
                break;
        }
        if (!skip && !has_tag(text, n, s, e) &&
            !is_address(text, n, s, e)) {
            *start = s;
            *len = (u16)(e - s);
            return 1;
        }
    }
}

/* ---- the personal dictionary file ---- */

static int personal_path(char *buf, const char *name)
{
    char dir[GUS_PATH_MAX];
    int r = os_dir_config(dir, sizeof dir);

    return r != GE_OK ? r : os_path_join(buf, GUS_PATH_MAX, dir, name);
}

/* Reads the words of the file; lines that are not words are passed over, and
 * so is what does not fit. A missing file is an empty one. */
static int load_personal(void)
{
    char path[GUS_PATH_MAX], line[SP_WORD_MAX + 2];
    IoRd in;
    SpWord w;
    OsFile f;
    u8 *buf;
    i16 n;
    int more, partial = 0;
    int r = personal_path(path, "personal.dic");

    if (r != GE_OK)
        return r;
    f = os_open(path, OS_RD);
    if (f < 0)
        return f == GE_NOTFOUND ? GE_OK : f;
    buf = (u8 *)mem_palloc(IO_BUF);
    if (buf == NULL) {
        os_close(f);
        return GE_NOMEM;
    }
    io_rd_file(&in, f, buf, IO_BUF);
    while (r == GE_OK) {
        n = io_get_line(&in, line, sizeof line, &more);
        if (n < 0 && n != GE_TOOBIG)
            break;
        if (n > 0 && !partial && sp_prepare(&w, (const u8 *)line, (u16)n))
            r = spl_add(&sp_personal, &w);
        partial = more;
    }
    if (r == GE_OK)
        r = io_rd_err(&in);
    os_close(f);
    mem_pfree(buf);
    return r == GE_TOOBIG ? GE_OK : r;
}

static int write_all(OsFile f, const u8 *buf, i16 n)
{
    n = os_write(f, buf, (u16)n);
    return n < 0 ? n : GE_OK;
}

/* Writes the old file, if any, and the new word to `out`. */
static int copy_and_add(OsFile old, OsFile out, const SpWord *w)
{
    u8 *buf = (u8 *)mem_palloc(IO_BUF);
    u8 last = '\n';
    i16 n = 0;
    int r = GE_OK;

    if (buf == NULL)
        return GE_NOMEM;
    while (old >= 0 && r == GE_OK && (n = os_read(old, buf, IO_BUF)) > 0) {
        last = buf[n - 1];
        r = write_all(out, buf, n);
    }
    if (n < 0)
        r = n;
    if (r == GE_OK) {
        n = 0;
        if (last != '\n')
            buf[n++] = '\n';
        memcpy(buf + n, w->text, w->n);
        n = (i16)(n + w->n);
        buf[n++] = '\n';
        r = write_all(out, buf, n);
    }
    mem_pfree(buf);
    return r;
}

/* Adds the word at the end of the file. The file is copied as it is on the
 * disk, so words from another session and comments survive, and replaced
 * in one step. */
static int save_personal(const SpWord *w)
{
    char path[GUS_PATH_MAX], temp[GUS_PATH_MAX], name[16];
    OsFile old, out;
    int r, r2;

    gus_fmt(name, sizeof name, "pd%lu.tmp",
            (unsigned long)(os_pid() & 0xFFFFUL));
    r = personal_path(path, "personal.dic");
    if (r == GE_OK)
        r = personal_path(temp, name);
    if (r != GE_OK)
        return r;
    old = os_open(path, OS_RD);
    if (old < 0 && old != GE_NOTFOUND)
        return old;
    out = os_open(temp, OS_WR | OS_CREATE | OS_TRUNC);
    r = out;
    if (out >= 0) {
        r = copy_and_add(old, out, w);
        if (r == GE_OK)
            r = os_sync(out);
        r2 = os_close(out);
        if (r == GE_OK)
            r = r2;
    }
    if (old >= 0) {
        os_close(old);
        if (r == GE_OK)
            r = os_copy_mode(path, temp);
    }
    if (r == GE_OK)
        r = os_rename(temp, path);
    if (r != GE_OK && out >= 0)
        os_remove(temp);
    return r;
}

/* CONTRACT NOTE: when the file cannot be written the word still counts for
 * this session and the error is returned. GE_RANGE: not a word; GE_TOOBIG:
 * the dictionary is full; GE_NOTFOUND: spelling is off. */
int sp_add(const u8 *word, u16 n)
{
    SpWord w;
    int r;

    if (!sp_is_open())
        return GE_NOTFOUND;
    if (!sp_prepare(&w, word, n))
        return GE_RANGE;
    if (spl_find(&sp_personal, &w))
        return GE_OK;
    r = spl_add(&sp_personal, &w);
    return r == GE_OK ? save_personal(&w) : r;
}

int sp_ignore(const u8 *word, u16 n)
{
    SpWord w;

    if (!sp_is_open())
        return GE_NOTFOUND;
    return sp_prepare(&w, word, n) ? spl_add(&ignored, &w) : GE_RANGE;
}

/* ---- opening and closing ---- */

int sp_is_open(void)
{
    return open_name[0] != '\0';
}

int sp_open(const char *language)
{
    char dir[GUS_PATH_MAX], path[GUS_PATH_MAX], name[NAME_LEN + 4];
    int r;

    if (sp_is_open() && strcmp(language, open_name) == 0)
        return GE_OK;
    sp_close();
    if (language[0] == '\0' || strlen(language) >= NAME_LEN)
        return GE_NOTFOUND;
    gus_fmt(name, sizeof name, "%s.gsd", language);
    r = os_dir_lib(dir, sizeof dir);
    if (r == GE_OK)
        r = os_path_join(path, sizeof path, dir, name);
    if (r == GE_OK)
        r = spd_open(path);
    if (r != GE_OK)
        return r;
    spl_init(&sp_personal, PERSONAL_WORDS, PERSONAL_BYTES);
    spl_init(&ignored, IGNORED_WORDS, IGNORED_BYTES);
    gus_strlcpy(open_name, language, sizeof open_name);
    /* A personal dictionary that cannot be read does not stop the check. */
    if (load_personal() == GE_NOMEM) {
        sp_close();
        return GE_NOMEM;
    }
    return GE_OK;
}

void sp_close(void)
{
    if (!sp_is_open())
        return;
    spd_close();
    spl_free(&sp_personal);
    spl_free(&ignored);
    open_name[0] = '\0';
}
