/* gssload.c -- reads .gss style sheets (docs/formats/gss.md).
 *
 * A style's line says everything about the style: it starts from the style
 * named by base=, else from the built-in of the same name, else from p, and
 * not from what an earlier line for the same style has set. base= and p mean
 * the styles as the lines above have left them.
 *
 * Whatever makes no sense is skipped and counted as unknown: keys, values,
 * bad tags, lines that are neither a header nor a style, and what goes
 * beyond LINE_CAP bytes in a line. */
#include "gss_int.h"
#include "guscore.h"
#include "gusmem.h"
#include <string.h>

#define LINE_CAP 512U
#define SIZE_MIN PR_PT(1)
#define SIZE_MAX_PT PR_PT(500)
#define LEN_MAX PR_PT(2000)

static char *line;              /* LINE_CAP bytes while something is read */

/* Returns 1 if the caller has to give it back, or GE_NOMEM. */
static int take_line(void)
{
    if (line != NULL)
        return 0;
    line = (char *)mem_palloc(LINE_CAP);
    return line != NULL ? 1 : GE_NOMEM;
}

static void give_line(int mine)
{
    if (mine) {
        mem_pfree(line);
        line = NULL;
    }
}

/* ---- values ---- */

/* Parses a number of points with decimals, "-10.5", into millipoints.
 * Digits after the third decimal are dropped. Returns 0 if s is not a
 * number or beyond LEN_MAX. */
static int parse_points(const char *s, PrLen *out)
{
    PrLen v = 0;
    int neg = *s == '-', digits = 0, dec = -1;

    if (neg)
        s++;
    for (; *s != '\0'; s++) {
        if (*s == '.' && dec < 0) {
            dec = 0;
            continue;
        }
        if (!gus_isdigit((u8)*s))
            return 0;
        digits = 1;
        if (dec >= 3)
            continue;
        v = v * 10 + (*s - '0');
        if (dec >= 0)
            dec++;
        if (v > LEN_MAX)
            return 0;
    }
    for (dec = dec < 0 ? 0 : dec; dec < 3; dec++)
        v *= 10;
    if (!digits || v > LEN_MAX)
        return 0;
    *out = neg ? -v : v;
    return 1;
}

/* Index of s in a table of n names, or -1. */
static int one_of(const char *s, const char *const *names, u16 n)
{
    u16 i;

    for (i = 0; i < n; i++)
        if (strcmp(names[i], s) == 0)
            return (int)i;
    return -1;
}

/* Sets *out to the number of a name; 0 if it is not in the table. */
static int set_name(u8 *out, const char *s, const char *const *names, u16 n)
{
    int i = one_of(s, names, n);

    if (i < 0)
        return 0;
    *out = (u8)i;
    return 1;
}

/* A switch: "on", "off", or the key alone (value NULL) for on. */
static int set_switch(u8 *out, const char *value)
{
    if (value == NULL || strcmp(value, "on") == 0)
        *out = 1;
    else if (strcmp(value, "off") == 0)
        *out = 0;
    else
        return 0;
    return 1;
}

/* Cuts s at the first c; returns what follows it, or NULL. */
static char *cut(char *s, int c)
{
    char *p = strchr(s, c);

    if (p != NULL)
        *p++ = '\0';
    return p;
}

static int set_font(u8 *out, char *value)
{
    static const char *const family[] = { "times", "helv", "courier" };
    static const char *const face[] = {
        "", "bold", "italic", "bolditalic"
    };
    const char *f = cut(value, '-');
    int a = one_of(value, family, GUS_COUNT(family));
    int b = f == NULL ? 0 : one_of(f, face, GUS_COUNT(face));

    if (a < 0 || b < 0 || (f != NULL && b == 0))
        return 0;
    *out = (u8)(a * 4 + b);
    return 1;
}

/* The screen= list. It replaces the way the text looks; the indent and what
 * stands before the text change only if the list names them, so that
 * "@li screen=dim" still shows a bullet. Returns the number of words that
 * mean nothing. */
static u16 set_screen(GssScreen *c, char *value, int *prefix)
{
    static const char *const names[] = {
        "bold", "under", "dim", "upper", "center"
    };
    char *next, *p;
    i32 n;
    u16 bad = 0;
    int i;

    c->flags &= (u8)~(GSS_S_BOLD | GSS_S_UNDER | GSS_S_DIM | GSS_S_UPPER |
                      GSS_S_CENTER);
    for (; value != NULL; value = next) {
        next = cut(value, ',');
        i = one_of(value, names, GUS_COUNT(names));
        if (i >= 0) {
            c->flags |= (u8)(1U << i);
        } else if (strncmp(value, "indent=", 7) == 0) {
            i = gus_atoi(value + 7, &n);
            if (i == 0 || value[7 + i] != '\0' || n < 0 || n > 40)
                bad++;
            else
                c->indent = (u8)n;
        } else if (strncmp(value, "prefix=", 7) == 0) {
            c->flags &= (u8)~(GSS_S_NUMBER | GSS_S_ALPHA);
            gus_strlcpy(c->prefix, value + 7, sizeof c->prefix);
            for (p = c->prefix; *p; p++)
                if (*p == '~')
                    *p = ' ';
            *prefix = 1;
        } else if (*value != '\0' && strcmp(value, "none") != 0) {
            bad++;
        }
    }
    return bad;
}

/* The measure that a key sets, or NULL, and its least value. */
static PrLen *len_field(GssPrint *p, const char *key, PrLen *least)
{
    *least = 0;
    if (strcmp(key, "before") == 0)
        return &p->space_before;
    if (strcmp(key, "after") == 0)
        return &p->space_after;
    if (strcmp(key, "left") == 0)
        return &p->indent_left;
    if (strcmp(key, "right") == 0)
        return &p->indent_right;
    *least = -LEN_MAX;
    if (strcmp(key, "first") == 0)
        return &p->indent_first;
    *least = SIZE_MIN;
    if (strcmp(key, "size") == 0)
        return &p->size;
    if (strcmp(key, "lead") == 0)
        return &p->leading;
    return NULL;
}

/* ---- lines ---- */

/* Applies one setting. Returns the number of things not understood. */
static u16 set_key(GssStyle *d, const char *key, char *value, int *prefix)
{
    static const char *const aligns[] = {
        "left", "center", "right", "justify"
    };
    static const char *const markers[] = {
        "none", "bullet", "dash", "number", "alpha"
    };
    GssPrint *p = &d->print;
    PrLen v, least, *f;
    int ok = 0;

    if (strcmp(key, "keep") == 0)
        return (u16)!set_switch(&p->keep_next, value);
    if (strcmp(key, "break") == 0)
        return (u16)!set_switch(&p->break_before, value);
    if (strcmp(key, "widow") == 0)
        return (u16)!set_switch(&p->widow_ctl, value);
    if (value == NULL)
        return 1;
    if (strcmp(key, "screen") == 0)
        return set_screen(&d->screen, value, prefix);
    f = len_field(p, key, &least);
    if (f != NULL) {
        ok = parse_points(value, &v) && v >= least &&
            (f != &p->size || v <= SIZE_MAX_PT);
        if (ok)
            *f = v;
    } else if (strcmp(key, "font") == 0) {
        ok = set_font(&p->font, value);
    } else if (strcmp(key, "align") == 0) {
        ok = set_name(&p->align, value, aligns, GUS_COUNT(aligns));
    } else if (strcmp(key, "marker") == 0) {
        ok = set_name(&p->marker, value, markers, GUS_COUNT(markers));
        if (ok && !*prefix)
            gss_marker_screen(d);
    }
    return (u16)!ok;
}

/* Cuts the next word off the line at *at; NULL if there is none. */
static char *next_word(char **at)
{
    char *s = *at, *w;

    while (gus_isspace((u8)*s))
        s++;
    w = s;
    while (*s != '\0' && !gus_isspace((u8)*s))
        s++;
    if (*s != '\0')
        *s++ = '\0';
    *at = s;
    return *w != '\0' ? w : NULL;
}

/* The value of the last base= setting in a line, copied to buf, or NULL. */
static const char *find_base(const char *s, char *buf, u16 size)
{
    const char *found = NULL;
    u16 n;

    while (*s != '\0') {
        while (gus_isspace((u8)*s))
            s++;
        if (strncmp(s, "base=", 5) == 0) {
            for (n = 0, s += 5; *s != '\0' && !gus_isspace((u8)*s); s++)
                if (n + 1U < size)
                    buf[n++] = *s;
            buf[n] = '\0';
            found = buf;
        }
        while (*s != '\0' && !gus_isspace((u8)*s))
            s++;
    }
    return found;
}

static int tag_ok(const char *s)
{
    u16 n = 0;

    for (; *s != '\0'; s++, n++)
        if (!gus_islower((u8)*s) && !gus_isdigit((u8)*s) && *s != '_' &&
            *s != '-')
            return 0;
    return n > 0 && n < TXS_NAME_MAX;
}

/* The settings a style starts from: over defaults of the sheet's own, what it
 * has. */
static void start_style(const GssSheet *s, GssStyle *d, const char *tag,
                        const char *base, u16 *bad)
{
    const GssStyle *from = base != NULL ? gss_find(s, base) : NULL;
    const GssStyle *own = s->base != NULL ? gss_find(s, tag) : NULL;
    int id = gss_builtin(tag);
    size_t n = strlen(tag);

    if (base != NULL && from == NULL)
        ++*bad;
    if (from != NULL) {
        *d = *from;
    } else if (own != NULL && own->defined) {
        *d = *own;
    } else if (id >= 0) {
        gss_default(d, id);
    } else {
        *d = s->builtin[TXS_P];
        if (tag[n - 1] >= '2' && tag[n - 1] <= '0' + GSS_LEVELS)
            d->level = (u8)(tag[n - 1] - '0');
    }
    strcpy(d->name, tag);
}

/* Takes the line of a style, without its '@'. */
static int read_style(GssSheet *s, char *at, u16 *bad)
{
    GssStyle d, *to;
    char base[TXS_NAME_MAX + 1];
    char *tag = gus_isspace((u8)*at) ? NULL : next_word(&at);
    char *word, *value;
    int prefix = 0;

    if (tag == NULL || !tag_ok(tag)) {
        ++*bad;
        return GE_OK;
    }
    start_style(s, &d, tag, find_base(at, base, sizeof base), bad);
    while ((word = next_word(&at)) != NULL) {
        value = cut(word, '=');
        if (strcmp(word, "base") != 0 || value == NULL)
            *bad = (u16)(*bad + set_key(&d, word, value, &prefix));
    }
    to = gss_find(s, tag);
    if (to == NULL) {
        if (s->nuser == GUS_COUNT(s->user))
            return GE_TOOBIG;
        to = gss_add(s, tag);
        if (to == NULL)
            return GE_NOMEM;
    }
    *to = d;
    return GE_OK;
}

/* Reads a line into `line`. What does not fit is skipped and counted,
 * together with the word that it cuts. */
static int read_line(IoRd *r, u16 *bad)
{
    char rest[32];
    int more = 0;
    i16 n = io_get_line(r, line, LINE_CAP, &more);

    if (n != GE_TOOBIG)
        return n < 0 ? n : GE_OK;
    if (!more)
        return GE_OK;
    ++*bad;
    n = (i16)strlen(line);
    while (n > 0 && !gus_isspace((u8)line[n - 1]))
        n--;
    line[n] = '\0';
    while (more) {
        n = io_get_line(r, rest, sizeof rest, &more);
        if (n < 0 && n != GE_TOOBIG)
            return n == GE_EOF ? GE_OK : n;
    }
    return GE_OK;
}

static int check_header(IoRd *r, u16 *bad)
{
    static const char magic[] = "%gus style ";
    const char *p = line + sizeof magic - 1;
    int rc = read_line(r, bad);

    if (rc != GE_OK)
        return rc == GE_EOF ? GE_FORMAT : rc;
    if (strncmp(line, magic, sizeof magic - 1) != 0 || *p == '\0')
        return GE_FORMAT;
    if (strcmp(p, "1") == 0)
        return GE_OK;
    for (; *p != '\0'; p++)
        if (!gus_isdigit((u8)*p))
            return GE_FORMAT;
    return GE_VERSION;
}

/* The lines after the header. */
static int read_body(GssSheet *s, IoRd *r, u16 *bad)
{
    int rc = GE_OK;

    io_rd_chars(r, IO_CH_KEEP, 0);
    while (rc == GE_OK && (rc = read_line(r, bad)) == GE_OK) {
        if (line[0] == '@')
            rc = read_style(s, line + 1, bad);
        else if (line[0] != '%' && line[0] != '\0')
            ++*bad;
    }
    return rc == GE_EOF ? io_rd_err(r) : rc;
}

/* Back to the defaults, which may be the sheet's own. */
static int restart(GssSheet *s)
{
    IoRd r;
    u16 bad = 0;
    int rc = GE_OK, mine;

    if (s->plain)
        return GE_OK;
    gss_reset(s);
    if (s->base != NULL) {
        mine = take_line();
        if (mine < 0)
            return mine;
        io_rd_mem(&r, (const u8 *)s->base, (u16)strlen(s->base));
        rc = check_header(&r, &bad);
        if (rc == GE_OK)
            rc = read_body(s, &r, &bad);
        give_line(mine);
    }
    s->plain = (u8)(rc == GE_OK);
    return rc;
}

/* Keeps a copy of the text of the defaults. */
static int keep_base(GssSheet *s, const char *text)
{
    const u16 n = (u16)(strlen(text) + 1);
    char *p = (char *)mem_palloc(n);

    if (p == NULL)
        return GE_NOMEM;
    memcpy(p, text, n);
    mem_pfree(s->base);
    s->base = p;
    s->plain = 0;
    s->more = 0;
    return GE_OK;
}

int gss_set_defaults(GssSheet *s, const char *text)
{
    const int rc = keep_base(s, text);

    return rc == GE_OK ? restart(s) : rc;
}

int gss_set_more(GssSheet *s, const char *text)
{
    const int rc = keep_base(s, text);

    s->more = (u8)(rc == GE_OK);
    return rc;
}

int gss_read_more(GssSheet *s)
{
    int rc;

    if (!s->more)
        return GE_OK;
    s->more = 0;                /* reading looks for styles, too */
    rc = restart(s);
    s->more = (u8)(rc == GE_NOMEM);
    return rc;
}

/* An error before the header is accepted leaves the sheet as it was; a
 * later one leaves the built-in defaults. */
int gss_load(GssSheet *s, IoRd *r, u16 *unknown)
{
    u16 bad = 0;
    int rc, mine = take_line();

    if (unknown != NULL)
        *unknown = 0;
    if (mine < 0)
        return mine;
    rc = check_header(r, &bad);
    if (rc != GE_OK) {
        give_line(mine);
        return rc;
    }
    s->more = 0;                /* restart() reads it */
    rc = restart(s);
    if (rc == GE_OK) {
        s->plain = 0;
        rc = read_body(s, r, &bad);
    }
    give_line(mine);
    if (rc != GE_OK)
        (void)restart(s);
    if (unknown != NULL)
        *unknown = bad;
    return rc;
}

/* ---- finding the sheet ---- */

static int load_file(GssSheet *s, const char *path)
{
    u8 *buf;
    IoRd r;
    OsFile f = os_open(path, OS_RD);
    int rc = GE_NOMEM;

    if (f < 0)
        return f;
    buf = (u8 *)mem_palloc(512);
    if (buf != NULL) {
        io_rd_file(&r, f, buf, 512);
        rc = gss_load(s, &r, NULL);
    }
    mem_pfree(buf);
    os_close(f);
    return rc;
}

/* Loads dir/styles/name, where get_dir gives dir. */
static int load_shared(GssSheet *s, int (*get_dir)(char *, u16),
                       const char *name)
{
    char dir[GUS_PATH_MAX];
    char path[GUS_PATH_MAX];

    if (get_dir(dir, sizeof dir) != GE_OK ||
        os_path_join(path, sizeof path, dir, "styles") != GE_OK ||
        os_path_join(dir, sizeof dir, path, name) != GE_OK)
        return GE_NOTFOUND;
    return load_file(s, dir);
}

/* Loads the sheet from the directory of the document. */
static int load_beside(GssSheet *s, const char *doc_path, const char *name)
{
    char path[GUS_PATH_MAX];
    u16 n = (u16)(os_path_base(doc_path) - doc_path);

    if (n + strlen(name) >= sizeof path)
        return GE_NOTFOUND;
    memcpy(path, doc_path, n);
    strcpy(path + n, name);
    return load_file(s, path);
}

/* CONTRACT NOTE: a document without a "style" property gives GE_NOTFOUND,
 * too. A sheet that is there but cannot be read ends the search with its
 * error; the sheet then has the defaults. */
int gss_load_for(GssSheet *s, const TxDoc *doc, const char *doc_path)
{
    const char *name = tx_prop_get(doc, "style");
    int rc = GE_NOTFOUND;

    if (restart(s) == GE_NOMEM)
        return GE_NOMEM;
    if (name == NULL || *name == '\0')
        return GE_NOTFOUND;
    if (doc_path != NULL && *doc_path != '\0')
        rc = load_beside(s, doc_path, name);
    if (rc == GE_NOTFOUND)
        rc = load_shared(s, os_dir_config, name);
    if (rc == GE_NOTFOUND)
        rc = load_shared(s, os_dir_lib, name);
    return rc;
}
