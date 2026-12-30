/* caimpsc.c -- reading the files of sc, the spreadsheet calculator (CA-19).
 *
 * A file is a list of commands, one on a line. Rows count from 0. Formulas are
 * written in infix; what they give is not in the file, so that one which has
 * no counterpart here is shown as its text. The format is that of sc 7.16
 * (gram.y, write_fd). */
#include "ca_int.h"
#include "ca_more.h"

#ifndef GUS_DOS

#define LINE_MAX_ 1200
#define OUT_MAX 1000
#define NESTED 40

typedef struct Sc {
    CaBook *b;
    u8 sheet;
    CaImp *im;
    const char *s;              /* what is left of a formula */
    u16 n;                      /* characters in out */
    u8 deep, bad;
    char out[OUT_MAX + 1];
    char line[LINE_MAX_];
} Sc;

/* The functions: %1 to %3 are the arguments, %* all of them. An r in front:
 * the range may be the second argument, too, and becomes the first. */
static const struct {
    const char *name;
    signed char args;           /* -1: any number */
    const char *text;
} fns[] = {
    { "sum", 1, "SUM(%1)" }, { "prod", 1, "PRODUCT(%1)" },
    { "avg", 1, "AVERAGE(%1)" }, { "stddev", 1, "STDEV(%1)" },
    { "count", 1, "COUNT(%1)" }, { "max", -1, "MAX(%*)" },
    { "min", -1, "MIN(%*)" }, { "rows", 1, "ROWS(%1)" },
    { "cols", 1, "COLUMNS(%1)" }, { "abs", 1, "ABS(%1)" },
    { "fabs", 1, "ABS(%1)" }, { "acos", 1, "ACOS(%1)" },
    { "asin", 1, "ASIN(%1)" }, { "atan", 1, "ATAN(%1)" },
    { "atan2", 2, "ATAN2(%2,%1)" }, { "ceil", 1, "(-INT(-(%1)))" },
    { "cos", 1, "COS(%1)" }, { "exp", 1, "EXP(%1)" },
    { "floor", 1, "INT(%1)" }, { "hypot", 2, "SQRT((%1)^2+(%2)^2)" },
    { "ln", 1, "LN(%1)" }, { "log", 1, "LOG10(%1)" },
    { "pow", 2, "POWER(%1,%2)" }, { "sin", 1, "SIN(%1)" },
    { "sqrt", 1, "SQRT(%1)" }, { "tan", 1, "TAN(%1)" },
    { "dtr", 1, "RADIANS(%1)" }, { "rtd", 1, "DEGREES(%1)" },
    { "rnd", 1, "ROUND(%1,0)" }, { "round", 2, "ROUND(%1,%2)" },
    { "if", 3, "IF(%1,%2,%3)" }, { "pv", 3, "PV(%2,%3,-(%1))" },
    { "fv", 3, "FV(%2,%3,-(%1))" }, { "pmt", 3, "PMT(%2,%3,-(%1))" },
    { "now", 0, "((NOW()-25569)*86400)" },
    { "year", 1, "YEAR((%1)/86400+25569)" },
    { "month", 1, "MONTH((%1)/86400+25569)" },
    { "day", 1, "DAY((%1)/86400+25569)" },
    { "hour", 1, "HOUR((%1)/86400+25569)" },
    { "minute", 1, "MINUTE((%1)/86400+25569)" },
    { "second", 1, "SECOND((%1)/86400+25569)" },
    { "tts", 3, "((%1)*3600+(%2)*60+(%3))" },
    { "upper", 1, "UPPER(%1)" }, { "lower", 1, "LOWER(%1)" },
    { "capital", 1, "PROPER(%1)" }, { "ston", 1, "VALUE(%1)" },
    { "eqs", 2, "EXACT(%1,%2)" }, { "substr", 3, "MID(%1,%2,(%3)-(%2)+1)" },
    { "index", 2, "rINDEX(%1,%2)" }, { "stindex", 2, "rINDEX(%1,%2)" },
    { "index", 3, "INDEX(%1,%2,%3)" }, { "stindex", 3, "INDEX(%1,%2,%3)" },
    /* the results lie next to the range */
    { "vlookup", 3, "rVLOOKUP(%2,OFFSET(%1,0,0,ROWS(%1),(%3)+1),(%3)+1)" },
    { "hlookup", 3, "rHLOOKUP(%2,OFFSET(%1,0,0,(%3)+1),(%3)+1)" },
    { "nval", 2, "INDIRECT(%1&((%2)+1))" },
    { "sval", 2, "INDIRECT(%1&((%2)+1))" },
    { "pi", 0, "PI()" }, { "err", 0, "#VALUE!" }, { "myrow", 0, "(ROW()-1)" },
    { "mycol", 0, "(COLUMN()-1)" }
};

static void blanks(Sc *w)
{
    while (*w->s == ' ' || *w->s == '\t')
        w->s++;
}

/* Puts text at a place of what has been made. */
static void put(Sc *w, u16 at, const char *s)
{
    const u16 n = (u16)strlen(s);

    if (w->n + n > OUT_MAX) {
        w->bad = 1;
        return;
    }
    memmove(w->out + at + n, w->out + at, (u16)(w->n - at));
    memcpy(w->out + at, s, n);
    w->n = (u16)(w->n + n);
}

static void add(Sc *w, const char *s)
{
    put(w, w->n, s);
}

static void addc(Sc *w, char c)
{
    char s[2];

    s[0] = c;
    s[1] = 0;
    put(w, w->n, s);
}

/* A cell at *s: [$]COL[$]ROW, not followed by a letter. Returns the characters
 * and writes ours, one row lower. */
static u16 place(const char *s, char *buf)
{
    u32 col = 0, row = 0;
    u16 i = 0, letters = 0, digits = 0;
    int fc = 0, fr = 0;

    if (s[i] == '$') {
        fc = 1;
        i++;
    }
    for (; gus_isalpha((u8)s[i]); i++, letters++)
        col = col * 26 + (u32)(gus_toupper((u8)s[i]) - 'A' + 1);
    if (s[i] == '$') {
        fr = 1;
        i++;
    }
    for (; gus_isdigit((u8)s[i]) && digits < 7; i++, digits++)
        row = row * 10 + (u32)(s[i] - '0');
    if (letters == 0 || letters > 2 || digits == 0 ||
        gus_isalnum((u8)s[i]) || s[i] == '_' || s[i] == '(')
        return 0;
    if (fc)
        *buf++ = '$';
    if (col > FM_COLS || row >= FM_ROWS) {
        strcpy(buf, "?");               /* off the sheet: no formula */
        return i;
    }
    buf += fm_col_name((u16)(col - 1), buf);
    if (fr)
        *buf++ = '$';
    gus_utoa(row + 1, buf);
    return i;
}

static void expr(Sc *w, int least);

/* The arguments are text now, from `from` on, with their ends in at[]; they
 * go into the pattern of the function. */
static void fill_in(Sc *w, u16 from, const u16 *at, u16 k, const char *t)
{
    char *old;
    const u16 len = (u16)(w->n - from);
    u16 a, z, i;
    int turned = 0;

    old = mem_palloc((u16)(len + 1));
    if (old == NULL) {
        w->bad = 1;
        return;
    }
    memcpy(old, w->out + from, len);
    old[len] = 0;
    w->n = from;
    if (*t == 'r') {                    /* is the first one a range? */
        t++;
        for (i = 0; i < at[1] - at[0] && old[i] != ':'; i++)
            ;
        turned = i == at[1] - at[0];
    }
    for (; *t; t++) {
        if (*t != '%') {
            addc(w, *t);
            continue;
        }
        t++;
        for (i = 0; i < k; i++) {
            if (*t != '*' && (u16)(*t - '1') !=
                (turned && i < 2 ? i ^ 1 : i))
                continue;
            if (*t == '*' && i > 0)
                addc(w, ',');
            a = (u16)(at[i] - from);
            for (z = (u16)(at[i + 1] - from); a < z; a++)
                addc(w, old[a]);
        }
    }
    mem_pfree(old);
}

/* @dts(y,m,d), or (m,d,y) if that is what the numbers must be. */
static void date(Sc *w, u16 from, const u16 *at)
{
    i32 v[2];
    char num[8];
    u16 i, n;

    for (i = 0; i < 2; i++) {           /* the second and the third */
        n = (u16)(at[i + 2] - at[i + 1]);
        n = (u16)GUS_MIN(n, sizeof num - 1);
        memcpy(num, w->out + at[i + 1], n);
        num[n] = 0;
        v[i] = 0;
        (void)gus_atoi(num, &v[i]);
    }
    fill_in(w, from, at, 3, v[0] > 12 || v[1] > 31
            ? "((DATE(%3,%1,%2)-25569)*86400)"
            : "((DATE(%1,%2,%3)-25569)*86400)");
}

static void function(Sc *w)
{
    char name[12];
    u16 n = 0, i, k = 0, at[FM_ARGS_MAX + 1];
    const u16 from = w->n;

    for (w->s++; gus_isalnum((u8)*w->s); w->s++)
        if (n < sizeof name - 1)
            name[n++] = (char)gus_tolower((u8)*w->s);
    name[n] = 0;
    blanks(w);
    at[0] = from;
    if (*w->s == '(') {
        w->s++;
        for (;;) {
            if (k == FM_ARGS_MAX) {
                w->bad = 1;
                return;
            }
            expr(w, 1);
            at[++k] = w->n;
            blanks(w);
            if (w->bad || (*w->s != ',' && *w->s != ')')) {
                w->bad = 1;
                return;
            }
            if (*w->s++ == ')')
                break;
        }
    }
    if (strcmp(name, "dts") == 0 && k == 3) {
        date(w, from, at);
        return;
    }
    for (i = 0; i < GUS_COUNT(fns); i++)
        if (strcmp(name, fns[i].name) == 0 &&
            (fns[i].args < 0 ? k > 0 : (u16)fns[i].args == k)) {
            fill_in(w, from, at, k, fns[i].text);
            return;
        }
    w->bad = 1;
}

static void term(Sc *w)
{
    char buf[FM_NUMTEXT + 10];
    const u16 from = w->n;
    FmNum x;
    u16 n;
    int k;

    if (++w->deep > NESTED) {
        w->bad = 1;
        return;
    }
    blanks(w);
    if (*w->s == '-' || *w->s == '+') {
        if (*w->s++ == '-')
            addc(w, '-');
        term(w);
    } else if (*w->s == '!' || *w->s == '~') {
        w->s++;
        add(w, "NOT(");
        term(w);
        addc(w, ')');
    } else if (*w->s == '(') {
        w->s++;
        addc(w, '(');
        expr(w, 1);
        blanks(w);
        if (*w->s == ')')
            w->s++;
        else
            w->bad = 1;
        addc(w, ')');
    } else if (*w->s == '@') {
        function(w);
    } else if (*w->s == '"') {
        for (addc(w, '"'), w->s++; *w->s && *w->s != '"'; w->s++) {
            if (*w->s == '\\' && w->s[1])
                w->s++;
            addc(w, *w->s);
            if (*w->s == '"')
                addc(w, '"');
        }
        addc(w, '"');
        if (*w->s)
            w->s++;
    } else if (gus_isdigit((u8)*w->s) || *w->s == '.') {
        k = fm_num_parse(w->s, (u16)strlen(w->s), &x);
        if (k <= 0) {
            w->bad = 1;
        } else {
            (void)fm_num_text(&x, buf);
            add(w, buf);
            w->s += k;
        }
    } else if ((n = place(w->s, buf)) > 0) {
        add(w, buf);
        w->s += n;
        blanks(w);
        if (*w->s == ':') {
            w->s++;
            blanks(w);
            n = place(w->s, buf);
            addc(w, ':');
            add(w, buf);
            w->s += n;
            w->bad |= n == 0;
        }
        w->bad |= buf[0] == '?' || (w->n && w->out[from] == '?');
    } else {                            /* a name */
        for (n = 0; gus_isalnum((u8)w->s[n]) || w->s[n] == '_'; n++)
            ;
        if (n == 0 || ca_name_find(w->b, w->s, n) < 0)
            w->bad = 1;
        for (; n > 0; n--)
            addc(w, *w->s++);
    }
    w->deep--;
}

/* Operators that bind at least as strongly as `least`. */
static void expr(Sc *w, int least)
{
    const u16 from = w->n;
    char c;
    int prec, two;

    if (++w->deep > NESTED)
        w->bad = 1;
    if (!w->bad)
        term(w);
    while (!w->bad) {
        blanks(w);
        c = *w->s;
        two = (c == '<' && (w->s[1] == '=' || w->s[1] == '>')) ||
            ((c == '>' || c == '!') && w->s[1] == '=');
        prec = c == '^' ? 7 : c == '*' || c == '/' || c == '%' ? 6
            : c == '+' || c == '-' || c == '#' ? 5
            : c == '<' || c == '>' || c == '=' || (c == '!' && two) ? 4
            : c == '&' ? 3 : c == '|' ? 2 : c == '?' ? 1 : 0;
        if (prec == 0 || prec < least)
            break;
        w->s++;
        switch (c) {
        case '?':
            put(w, from, "IF(");
            addc(w, ',');
            expr(w, 1);
            blanks(w);
            if (*w->s == ':')
                w->s++;
            else
                w->bad = 1;
            addc(w, ',');
            expr(w, 1);
            addc(w, ')');
            break;
        case '&':
        case '|':
        case '%':
            put(w, from, c == '&' ? "AND(" : c == '|' ? "OR(" : "MOD(");
            addc(w, ',');
            expr(w, prec + 1);
            addc(w, ')');
            break;
        case '#':                       /* & is weaker than + here */
            put(w, from, "(");
            addc(w, '&');
            expr(w, prec + 1);
            addc(w, ')');
            break;
        default:
            if (c == '!') {
                add(w, "<>");
            } else {
                addc(w, c);
                if (two)
                    addc(w, *w->s);
            }
            w->s += two;
            expr(w, prec + 1);
        }
    }
    w->deep--;
}

/* ================= lines ================= */

/* The cell a command is about; moves w->s over it. */
static int target(Sc *w, FmCell *at)
{
    char buf[16];
    u16 n;

    blanks(w);
    n = place(w->s, buf);
    if (n == 0)
        return 0;
    w->s += n;
    at->sheet = w->sheet;
    if (fm_cell_parse(buf, (u16)strlen(buf), at) == 0) {
        w->im->lost++;
        return 0;
    }
    blanks(w);
    return 1;
}

/* Keeps the look a cell has. */
static void look_of(Sc *w, const FmCell *at, CaCell *c)
{
    CaCell old;

    if (ca_st_value(&w->b->sheet[w->sheet]->st, at->row, at->col, &old) &&
        c->look == 0)
        c->look = old.look;
}

/* 1 if "..." at s is followed by #: strings put together, no plain text. */
static int joined(const char *s)
{
    for (s++; *s && *s != '"'; s++)
        if (*s == '\\' && s[1])
            s++;
    for (s += *s != 0; *s == ' '; s++)
        ;
    return *s == '#';
}

/* let, label, leftstring, rightstring: CELL = expression */
static int assign(Sc *w, int align, int text)
{
    FmCell at;
    CaCell c;
    const char *s;
    char *end;
    u16 n;

    if (!target(w, &at) || *w->s != '=')
        return GE_OK;
    w->s++;
    blanks(w);
    s = w->s;
    memset(&c, 0, sizeof c);
    if (align != FM_ALIGN_AUTO)
        c.look = ca_imp_look(w->b, "", align);
    look_of(w, &at, &c);
    if (text && *s == '"' && !joined(s)) {            /* quotation marks inside stand so */
        end = strrchr(w->line, '"');
        if (end > s) {
            n = (u16)(end - s - 1);
            for (*end = 0; n > 0 && *++s; )
                addc(w, *s == '\\' && s[1] == '"' ? *++s : *s);
            ca_imp_text(&c, w->out, w->n);
            return ca_imp_cell(w->b, w->sheet, w->im, at.row, at.col, &c);
        }
    }
    if (*s == 0)
        return GE_OK;
    addc(w, '=');
    expr(w, 1);
    blanks(w);
    if (*w->s != 0)
        w->bad = 1;
    w->out[w->n] = 0;
    n = (u16)(w->n - 1);
    if (!w->bad && fm_num_parse(w->out + 1, n, &c.v.u.n) == (int)n) {
        FmNum x = c.v.u.n;

        fm_val_set(&c.v, &x);
        return ca_imp_cell(w->b, w->sheet, w->im, at.row, at.col, &c);
    }
    ca_imp_text(&c, s, (u16)strlen(s)); /* shown if it cannot be */
    return ca_imp_formula(w->b, w->sheet, w->im, at.row, at.col,
                          w->bad ? NULL : w->out, &c);
}

/* format COL [COL] WIDTH DIGITS KIND */
static int column(Sc *w)
{
    char fmt[24];
    i32 v[3];
    u32 col = 0;
    int i, n, look;
    CaCol c;

    for (; gus_isalpha((u8)*w->s); w->s++)
        col = col * 26 + (u32)(gus_toupper((u8)*w->s) - 'A' + 1);
    v[0] = v[1] = v[2] = 0;
    for (i = 0; i < 3; i++) {
        blanks(w);
        n = gus_atoi(w->s, &v[i]);
        if (n <= 0)
            return GE_OK;
        w->s += n;
    }
    if (col == 0 || col > FM_COLS)
        return GE_OK;
    ca_imp_width(w->b, w->sheet, col - 1, (u32)GUS_MAX(v[0], 1));
    if (v[2] < 0 || v[2] > 1)
        return GE_OK;
    strcpy(fmt, v[1] > 0 ? "0." : "0");
    for (i = 0; i < GUS_MIN(v[1], 15); i++)
        strcat(fmt, "0");
    if (v[2] == 1)
        strcat(fmt, "E+00");
    look = ca_look_with(w->b, 0, fmt, 0, 0);
    ca_col_get(w->b->sheet[w->sheet], (u16)(col - 1), &c);
    c.look = (u16)GUS_MAX(look, 0);
    return ca_col_set(w->b->sheet[w->sheet], (u16)(col - 1), &c);
}

/* fmt CELL "code" */
static int cell_format(Sc *w)
{
    CaStore *st = &w->b->sheet[w->sheet]->st;
    FmCell at;
    CaCell c;
    char *end;
    int look;

    if (!target(w, &at) || *w->s != '"')
        return GE_OK;
    w->s++;
    end = strrchr(w->line, '"');
    if (end < w->s)
        return GE_OK;
    *end = 0;
    if (!fm_format_ok(w->s))
        return GE_OK;
    (void)ca_st_read(st, at.row, at.col, &c);
    look = ca_look_with(w->b, c.look, w->s, 0, 0);
    if (look <= 0)
        return GE_OK;
    c.look = (u16)look;
    return ca_st_write(st, at.row, at.col, &c);
}

/* define "NAME" CELL[:CELL] */
static int name(Sc *w)
{
    char buf[FM_NAME_MAX + 1];
    FmCell a, z;
    CaName *t;
    u16 n = 0;
    const int quoted = *w->s == '"';

    w->s += quoted;
    for (; *w->s && *w->s != (quoted ? '"' : ' '); w->s++)
        if (n < FM_NAME_MAX)
            buf[n++] = *w->s;
    buf[n] = 0;
    w->s += *w->s != 0;
    if (!target(w, &a))
        return GE_OK;
    z = a;
    if (*w->s == ':') {
        w->s++;
        if (!target(w, &z))
            return GE_OK;
    }
    if (!ca_name_ok(buf) || ca_name_find(w->b, buf, n) >= 0 ||
        ca_name_make(w->b, w->b->nnames) != GE_OK)
        return GE_OK;
    t = ca_name(w->b, (u16)(w->b->nnames - 1));
    strcpy(t->name, buf);
    t->set = 1;
    ca_range_set(&t->r, w->sheet, a.row, a.col, z.row, z.col);
    return GE_OK;
}

int ca_sc_load(CaBook *b, u8 sheet, IoRd *r, CaImp *im)
{
    static const char *const words[] = {
        "let", "label", "leftstring", "rightstring", "format", "fmt",
        "define", "set", "goto", "hide", "lock", "addnote", "#"
    };
    Sc *w = mem_pcalloc(sizeof *w);
    int rc = GE_OK, more, known = 0;
    i16 n;
    u16 i, k;

    if (w == NULL)
        return GE_NOMEM;
    w->b = b;
    w->sheet = sheet;
    w->im = im;
    while (rc == GE_OK) {
        n = io_get_line(r, w->line, LINE_MAX_, &more);
        if (n < 0 && n != GE_TOOBIG)
            break;
        while (more && io_peek(r) >= 0 && io_peek(r) != '\n')
            (void)io_getc(r);
        if (more)
            (void)io_getc(r);
        w->s = w->line;
        blanks(w);
        for (k = 0; gus_isalpha((u8)w->s[k]) || w->s[k] == '#'; k++)
            ;
        for (i = 0; i < GUS_COUNT(words); i++)
            if (strlen(words[i]) == k && memcmp(words[i], w->s, k) == 0)
                break;
        if (i == GUS_COUNT(words))
            continue;
        known += i != GUS_COUNT(words) - 1;
        w->s += k;
        blanks(w);
        w->n = 0;
        w->bad = w->deep = 0;
        rc = i == 0 ? assign(w, FM_ALIGN_AUTO, 0)
            : i == 1 ? assign(w, FM_ALIGN_CENTER, 1)
            : i == 2 ? assign(w, FM_ALIGN_AUTO, 1)
            : i == 3 ? assign(w, FM_ALIGN_RIGHT, 1)
            : i == 4 ? column(w) : i == 5 ? cell_format(w)
            : i == 6 ? name(w) : GE_OK;
    }
    if (rc == GE_OK && known == 0)
        rc = GE_FORMAT;
    mem_pfree(w);
    return rc;
}

#else
typedef int ca_sc_none;
#endif
