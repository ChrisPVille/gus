/* wrtroff.c -- writing troff (WR-32), for `groff -t`: requests only, with a few
 * macros for paragraphs, page heads and footnotes that the file itself
 * defines (docs/formats/tex.md). Tables are for tbl. */
#include "guschar.h"
#include "wr_int.h"
#include <string.h>

/* On the CMMC-68 only: the program for DOS has no room for these texts. */
#ifndef GUS_DOS

typedef struct Out {
    IoWr *w;
    const TxDoc *tx;
    const TxStore *t;
    GssSheet *sheet;
    PrPage page;
    const char *nl;
    u16 col;                    /* characters in this line */
    u16 count[3];               /* items of numbered lists, by level */
    PrLen after;                /* space the last paragraph wants below it */
    int font;                   /* of the paragraph, PR_* */
    u8 code;                    /* every blank counts */
    u8 cell;                    /* in a table: no place for notes */
} Out;

static void puts_(Out *o, const char *s)
{
    io_puts(o->w, s);
    o->col = (u16)(o->col + strlen(s));
}

static void nl(Out *o)
{
    io_puts(o->w, o->nl);
    o->col = 0;
}

static void line(Out *o, const char *s)
{
    io_puts(o->w, s);
    nl(o);
}

/* A length as " 12.5p". */
static void length(Out *o, PrLen v)
{
    const u32 u = (u32)(v < 0 ? -v : v);

    io_printf(o->w, " %s%lu.%03lup", v < 0 ? "-" : "",
              (unsigned long)(u / 1000), (unsigned long)(u % 1000));
}

static void request(Out *o, const char *name, PrLen v)
{
    io_puts(o->w, name);
    length(o, v);
    nl(o);
}

/* ================= text ================= */

static const char *font_name(int font)
{
    static const char *const name[] = {
        "R", "B", "I", "(BI", "(HR", "(HB", "(HI", "(HB", "(CR", "(CB",
        "(CI", "(CB"
    };

    return name[font >= 0 && font < 12 ? font : 0];
}

static void set_font(Out *o, int font)
{
    puts_(o, "\\f");
    puts_(o, font_name(font));
}

/* One character. The ones with a meaning have names. */
static void put_char(Out *o, u8 c, int inside)
{
    static const struct {
        u8 c;
        const char *s;
    } sign[] = {
        { '\\', "\\(rs" }, { '^', "\\(ha" }, { '~', "\\(ti" },
        { 0x85, "..." }, { '\t', "\\h'2m'" }
    };
    /* The names of groff for 128 to 159, "sq": a box for what is nothing. */
    static const char high[] =
        "EusqbqFn" "Bqsqdgdd" "a^%0vSfo" "OEsqvZsq"
        "sqoqcqlq" "rqbuenem" "a~tmvsfc" "oesqvz:Y";
    char name[3];
    u16 i;

    if (o->col == 0 && (c == '.' || c == '\''))
        puts_(o, "\\&");
    if ((c == '\'' && (inside || o->code)) || (c == '@' && inside)) {
        puts_(o, c == '@' ? "\\(at" : "\\(aq");
        return;
    }
    if (c == '-' && o->code) {
        puts_(o, "\\-");
        return;
    }
    for (i = 0; i < GUS_COUNT(sign); i++)
        if (sign[i].c == c) {
            puts_(o, sign[i].s);
            return;
        }
    if (c < 32)
        return;
    if (c >= 128 && c < 160) {
        memcpy(name, high + 2 * (c - 128), 2);
        name[2] = 0;
        puts_(o, "\\(");
        puts_(o, name);
        return;
    }
    io_putc(o->w, c == 127 ? '?' : c);
    o->col++;
}

/* A tag like {u+0141} goes out as groff names the character, \[u0141], or
 * \[u004E_0301] for a letter with an accent: its length. 0: there is none. */
static u16 put_tag(Out *o, const u8 *s, u16 n)
{
    static const u8 accent[] = {        /* 0x0300 and this */
        4, 6, 0x28, 1, 2, 7, 0x0C, 0, 0x27, 3, 0x0B, 0x0A, 0x26
    };
    char name[20];
    u8 c, mark, printed;
    u32 u;

    if (*s != '{' || (n = (u16)ch_tag(s, n, &u)) == 0)
        return 0;
    c = ch_latin(u, &mark, &printed);
    if (c != 0 && mark <= sizeof accent && mark != CH_A_STROKE)
        gus_fmt(name, sizeof name, "\\[u%04X_%04X]", c,
                0x300 + accent[mark - 1]);
    else
        gus_fmt(name, sizeof name, "\\[u%04lX]", (unsigned long)u);
    puts_(o, name);
    return n;
}

/* A blank; perhaps the end of a line in the file. next: what follows it. */
static void blank(Out *o, u8 next)
{
    if (o->code || next == ' ' || next == 0 || o->col == 0)
        puts_(o, "\\ ");
    else if (o->col > 70)
        nl(o);
    else
        puts_(o, " ");
}

static void text(Out *o, const u8 *s, u16 n)
{
    u16 i, k;

    for (i = 0; i < n; i++)
        if (s[i] == ' ')
            blank(o, i + 1 < n ? s[i + 1] : (u8)0);
        else if ((k = put_tag(o, s + i, (u16)(n - i))) > 0)
            i = (u16)(i + k - 1);
        else
            put_char(o, s[i], 0);
}

static void put_chars(Out *o, const u8 *s, u16 n, int inside)
{
    u16 k;

    for (; n > 0; n = (u16)(n - k), s += k) {
        k = put_tag(o, s, n);
        if (k == 0) {
            k = 1;
            put_char(o, *s, inside);
        }
    }
}

static void str(Out *o, const char *s)
{
    text(o, (const u8 *)s, (u16)strlen(s));
}

/* Text with a line below or through it, word by word so that it can be
 * broken: the line is drawn first, over the width of the word. */
static void ruled(Out *o, const u8 *s, u16 n, int strike)
{
    u16 i, k, j;

    for (i = 0; i < n; i = k) {
        if (s[i] == ' ') {
            blank(o, i + 1 < n ? s[i + 1] : (u8)0);
            k = (u16)(i + 1);
            continue;
        }
        for (k = i; k < n && s[k] != ' ' && k - i < 40; k++)
            ;
        if (k > i + 30 && k < n && s[k] != ' ')     /* not inside a tag */
            k = ch_tag_in(s, n, k, &j);
        puts_(o, strike ? "\\v'-.25m'\\l'\\w@" : "\\l'\\w@");
        put_chars(o, s + i, (u16)(k - i), 1);
        puts_(o, strike ? "@u\\(ru'\\v'.25m'\\h'-\\w@" : "@u\\(ul'\\h'-\\w@");
        put_chars(o, s + i, (u16)(k - i), 1);
        puts_(o, "@u'");
        put_chars(o, s + i, (u16)(k - i), 0);
    }
}

static void put_field(Out *o, u32 at, u16 n)
{
    char code[64];

    n = GUS_MIN(n, (u16)(sizeof code - 1));
    code[tx_read(o->t, at, (u8 *)code, n)] = 0;
    if (strcmp(code, "page") == 0) {
        puts_(o, "\\n%");
    } else if (strcmp(code, "pages") == 0) {
        puts_(o, "\\*(NP");
    } else if (strcmp(code, "date") == 0) {
        puts_(o, "\\*(DT");
    } else if (strcmp(code, "title") == 0) {
        str(o, o->page.title);
    } else if (strncmp(code, "merge ", 6) == 0) {
        puts_(o, "\\(Fo");
        str(o, code + 6);
        puts_(o, "\\(Fc");
    }
}

/* Characters from .. to-1 of a paragraph. */
static void runs(Out *o, u32 from, u32 to)
{
    u8 buf[128];
    u16 skip, n, attr;
    int note = 0, font;

    while (from < to) {
        n = wr_run(o->t, from, buf, (u16)GUS_MIN(to - from, sizeof buf),
                   &attr, &skip);
        if (n == 0)
            break;
        if (attr & TXA_FIELD)
            n = wr_part(o->t, from, to, TXA_FIELD);
        if (note && (!(attr & TXA_NOTE) || (attr & TXA_NOTE_1))) {
            puts_(o, o->cell ? "]" : "");
            if (!o->cell) {
                nl(o);
                line(o, ".ef");
            }
            note = 0;
        }
        if (!note && (attr & TXA_NOTE)) {
            /* The mark, joined to the word, then the note on its own. */
            puts_(o, o->cell ? " [" : "\\*(Nm\\c");
            if (!o->cell) {
                nl(o);
                line(o, ".fn");
            }
        }
        note = (attr & TXA_NOTE) != 0;
        font = note && !o->cell ? PR_TIMES : o->font;
        if (attr & TXA_MONO)
            font = PR_COURIER | (font & 3);
        if (attr & TXA_BOLD)
            font |= PR_F_BOLD;
        if (attr & TXA_ITALIC)
            font |= PR_F_ITALIC;
        set_font(o, font);
        if (attr & (TXA_SUPER | TXA_SUB))
            puts_(o, attr & TXA_SUPER ? "\\s-2\\v'-.4m'" : "\\s-2\\v'.3m'");
        if (attr & TXA_FIELD)
            put_field(o, from, n);
        else if (attr & (TXA_UNDER | TXA_STRIKE))
            ruled(o, buf + skip, (u16)(n - skip), !(attr & TXA_UNDER));
        else
            text(o, buf + skip, (u16)(n - skip));
        if (attr & (TXA_SUPER | TXA_SUB))
            puts_(o, attr & TXA_SUPER ? "\\v'.4m'\\s+2" : "\\v'-.3m'\\s+2");
        from += n;
    }
    if (note && o->cell)
        puts_(o, "]");
    nl(o);
    if (note && !o->cell)
        line(o, ".ef");
}

/* ================= the head of the file ================= */

static void head_text(Out *o, const char *s, u16 n)
{
    u16 k;
    u32 u;

    for (; n > 0; n--, s++)
        if (*s == ' ') {
            puts_(o, "\\ ");
        } else {
            k = (u16)ch_tag((const u8 *)s, n, &u);
            k = GUS_MAX(k, 1);
            put_chars(o, (const u8 *)s, k, 1);
            s += k - 1;
            n = (u16)(n - k + 1);
        }
}

/* A string for a third of a page's head. It is read in copy mode when it is
 * defined, so what must wait until it is used has two backslashes. */
static void head_part(Out *o, const char *name, const char *s)
{
    int k;
    u32 u;

    io_printf(o->w, ".ds %s \"", name);
    o->col = 1;
    for (; *s; s++) {
        if (*s != '&' || s[1] == 0) {
            k = ch_tag((const u8 *)s, (u16)strlen(s), &u);
            head_text(o, s, (u16)GUS_MAX(k, 1));
            s += GUS_MAX(k, 1) - 1;
            continue;
        }
        switch (*++s) {
        case 'p':
            puts_(o, "\\\\n%");
            break;
        case 'P':
            puts_(o, "\\\\*(NP");
            break;
        case 'd':
            puts_(o, "\\\\*(DT");
            break;
        case 't':
            head_text(o, o->page.title, (u16)strlen(o->page.title));
            break;
        case '&':
            puts_(o, "&");
            break;
        }
    }
    nl(o);
}

/* The name of a font for .ft, which wants it without the parenthesis. */
static void font_string(Out *o, const char *string, int font)
{
    const char *s = font_name(font);

    io_printf(o->w, ".ds %s %s", string, *s == '(' ? s + 1 : s);
    nl(o);
}

/* The page macros are those of Ossanna's troff tutorial: hd at the top, fo at
 * the place of the footnotes, which moves up as they come; fn and ef around
 * the text of one. pa begins a paragraph. */
static const char *const macros[] = {
    ".de hd",
    "'sp |\\\\n(hyu",
    ".ev 2",
    ".ps 10",
    ".vs 12p",
    ".lt \\\\n(lwu",
    ".ft \\\\*(Hf",
    ".tl '\\\\*(H1'\\\\*(H2'\\\\*(H3'",
    ".ev",
    "'sp |\\\\n(tmu",
    ".nr x 0 1",
    ".nr y 0-\\\\nb",
    ".ch fo -\\\\nbu",
    ".if \\\\n(dn .fz",
    ".ns",
    "..",
    ".de fo",
    ".nr dn 0",
    ".if \\\\nx \\{\\",
    ".ev 1",
    ".nf",
    ".FN",
    ".rm FN",
    ".if '\\\\n(.z'fy' .di",
    ".nr x 0",
    ".ev\\}",
    "'sp |\\\\n(fyu",
    ".ev 2",
    ".ps 10",
    ".vs 12p",
    ".lt \\\\n(lwu",
    ".ft \\\\*(Ff",
    ".tl '\\\\*(F1'\\\\*(F2'\\\\*(F3'",
    ".ev",
    "'bp",
    "..",
    ".de fx",
    ".if \\\\nx .di fy",
    "..",
    ".de fn",
    ".da FN",
    ".ev 1",
    ".ps 8",
    ".vs 9.6p",
    ".ll \\\\n(lwu",
    ".if \\\\n+x=1 .fs",
    ".fi",
    "\\s-2\\v'-.4m'\\\\n(fn\\v'.4m'\\s+2\\ \\c",
    "..",
    ".de ef",
    ".br",
    ".nr z \\\\n(.v",
    ".ev",
    ".di",
    ".nr y -\\\\n(dn",
    ".if \\\\nx=1 .nr y -(\\\\n(.v-\\\\nz)",
    ".ch fo \\\\nyu",
    ".if (\\\\n(nl+1v)>(\\\\n(.p+\\\\ny) .ch fo \\\\n(nlu+1v",
    "..",
    ".de fs",
    "\\l'1i'",
    ".br",
    "..",
    ".de fz",
    ".fn",
    ".nf",
    ".fy",
    ".ef",
    "..",
    ".\\\" size, leading, space before, indent, first line, indent right",
    ".de pa",
    ".br",
    ".ps \\\\$1",
    ".vs \\\\$2",
    ".sp \\\\$3",
    ".in \\\\$4",
    ".ll \\\\n(lwu-\\\\$6",
    ".ti +\\\\$5",
    "..",
    ".ds Nm \\s-2\\v'-.4m'\\\\n+(fn\\v'.4m'\\s+2",
    ".nr fn 0 1"
};

static void number(Out *o, const char *name, PrLen v)
{
    io_printf(o->w, ".nr %s", name);
    length(o, v);
    nl(o);
}

static void begin(Out *o)
{
    static const char *const part[2][3] = {
        { "H1", "H2", "H3" }, { "F1", "F2", "F3" }
    };
    const PrPage *p = &o->page;
    char date[12];
    int i;

    line(o, "'\\\" t");
    line(o, ".\\\" made by GUS Write; for: groff -t -Tps");
    line(o, ".ss 12 0");
    request(o, ".pl", p->height);
    request(o, ".po", p->left);
    request(o, ".ll", p->width - p->left - p->right);
    number(o, "lw", p->width - p->left - p->right);
    number(o, "hy", GUS_MAX(p->header_y - PR_PT(12), 0));
    number(o, "tm", GUS_MAX(p->top - PR_PT(12), PR_PT(12)));
    number(o, "fy", p->height - p->footer_y - PR_PT(12));
    number(o, "b", p->bottom);
    wr_today(date);
    io_printf(o->w, ".ds DT \"%s", date);
    nl(o);
    font_string(o, "Hf", p->header_font);
    font_string(o, "Ff", p->footer_font);
    line(o, ".\\\" the number of pages: fill it in after the first run");
    line(o, ".ds NP \"?");
    for (i = 0; i < 3; i++) {
        head_part(o, part[0][i], p->header[i]);
        head_part(o, part[1][i], p->footer[i]);
    }
    for (i = 0; i < (int)GUS_COUNT(macros); i++)
        line(o, macros[i]);
    line(o, ".wh 0 hd");
    line(o, ".wh \\n(.pu+1i fo");
    line(o, ".wh -\\nbu fx");
    line(o, ".ch fo -\\nbu");
    if (p->first_page != 1) {
        io_printf(o->w, ".pn %d", (int)p->first_page);
        nl(o);
    }
}

/* ================= paragraphs ================= */

/* Begins a paragraph: formats that differ from style to style. */
static void open_para(Out *o, const GssPrint *p, u16 pattr, PrLen before)
{
    int al = p->align;

    if (pattr & TXP_ALIGN)
        al = (pattr & TXP_ALIGN) == TXP_ALIGN_CENTER ? PR_ALIGN_CENTER
             : (pattr & TXP_ALIGN) == TXP_ALIGN_RIGHT ? PR_ALIGN_RIGHT
                                                      : PR_ALIGN_LEFT;
    io_printf(o->w, ".pa %lu", (unsigned long)(p->size / 1000));
    length(o, p->leading > 0 ? p->leading : p->size * 6 / 5);
    length(o, before);
    length(o, p->indent_left);
    length(o, p->indent_first);
    length(o, p->indent_right);
    nl(o);
    line(o, al == PR_ALIGN_JUSTIFY ? ".ad b" : al == PR_ALIGN_CENTER
            ? ".ad c" : al == PR_ALIGN_RIGHT ? ".ad r" : ".ad l");
    if (p->keep_next || (pattr & TXP_KEEP))
        line(o, ".ne 4v");
}

static void marker(Out *o, u16 style, const GssPrint *p)
{
    const int numbered = style >= TXS_OL;
    const u16 level = (u16)(style - (numbered ? TXS_OL : TXS_LI));
    u16 i;

    if (style < TXS_LI || style > TXS_OL3) {
        memset(o->count, 0, sizeof o->count);
        return;
    }
    for (i = (u16)(level + 1); i < 3; i++)
        o->count[i] = 0;
    if (!numbered) {
        o->count[level] = 0;
        puts_(o, "\\(bu");
    } else {
        o->col++;
        if (p->marker == GSS_M_ALPHA)
            io_putc(o->w, 'a' + o->count[level] % 26);
        else
            io_put_u32(o->w, (u32)o->count[level] + 1);
        puts_(o, ".");
        o->count[level]++;
    }
    /* To where the lines below begin. */
    puts_(o, "\\h'|0'");
    if (p->indent_first < 0)
        io_printf(o->w, "\\h'%lup'", (unsigned long)(-p->indent_first / 1000));
}

static int is_row(const Out *o, u32 pos)
{
    return pos < tx_len(o->t) &&
           WR_IS_ROW(tx_para_attr(o->t, pos) & TXP_STYLE);
}

/* End of the cell that starts at pos: its tab, or `end`. */
static u32 cell_end(const Out *o, u32 pos, u32 end)
{
    while (pos < end && (tx_char(o->t, pos) != '\t' ||
                         (tx_attr(o->t, pos) & TXA_NOTE)))
        pos++;
    return pos;
}

static u16 row_cells(const Out *o, u32 pos)
{
    const u32 end = tx_para_end(o->t, pos);
    u16 n = 1;

    while ((pos = cell_end(o, pos, end)) < end) {
        n++;
        pos++;
    }
    return n;
}

/* The table whose first row is at pos; returns what follows it. */
static u32 table(Out *o, u32 pos)
{
    const PrLen wide = o->page.width - o->page.left - o->page.right;
    const GssPrint *p = gss_print(o->sheet, "tr");
    u32 at, end, to;
    u16 cols = 1, i;

    for (at = pos; is_row(o, at); at = tx_para_end(o->t, at) + 1) {
        i = row_cells(o, at);
        cols = GUS_MAX(cols, i);
    }
    cols = GUS_MIN(cols, 40);
    open_para(o, p, 0, GUS_MAX(p->space_before, o->after) + PR_PT(3));
    line(o, ".TS");
    line(o, "allbox tab(\t);");
    for (i = 0; i < cols; i++)
        io_printf(o->w, "lw(%lup)%s", (unsigned long)
                  GUS_MAX(wide / cols / 1000 - 18, 6),
                  i + 1 < cols ? " " : ".");
    nl(o);
    o->cell = 1;
    for (; is_row(o, pos); pos = end + 1) {
        end = tx_para_end(o->t, pos);
        o->font = gss_print(o->sheet, (tx_attr(o->t, end) & TXP_STYLE) ==
                            TXS_TH ? "th" : "tr")->font;
        for (at = pos, i = 0; i < cols; i++) {
            to = cell_end(o, at, end);
            line(o, "T{");
            if (at < to)
                runs(o, at, to);
            io_puts(o->w, i + 1 < cols ? "T}\t" : "T}");
            at = to < end ? to + 1 : end;
        }
        nl(o);
    }
    o->cell = 0;
    line(o, ".TE");
    o->after = p->space_after + PR_PT(3);
    return pos;
}

static void para(Out *o, u32 pos, u32 end)
{
    const u16 pattr = tx_attr(o->t, end), style = pattr & TXP_STYLE;
    const char *name = tx_style_name(o->tx, style);
    const GssPrint *p = gss_print(o->sheet, name != NULL ? name : "p");

    open_para(o, p, pattr, p->space_before + o->after);
    o->font = p->font;
    o->code = style == TXS_CODE;
    set_font(o, o->font);
    marker(o, style, p);
    if (pos == end)
        puts_(o, "\\&");
    runs(o, pos, end);
    o->code = 0;
    o->after = p->space_after;
}

int wr_troff_save(const TxDoc *tx, IoWr *w, int crlf)
{
    Out *o = (Out *)mem_pcalloc(sizeof *o);
    u32 pos, end;
    int rc;

    if (o == NULL)
        return GE_NOMEM;
    o->w = w;
    o->tx = tx;
    o->t = tx->text;
    o->nl = crlf ? "\r\n" : "\n";
    rc = wr_sheet_new(&o->sheet, &wr_kind, tx, "");
    if (rc == GE_OK) {
        (void)gss_page_setup(tx, &o->page, NULL);
        gss_page_fonts(&o->page, o->sheet);
        begin(o);
        for (pos = 0; pos < tx_len(o->t) && io_wr_err(w) == GE_OK; ) {
            end = tx_para_end(o->t, pos);
            if (tx_attr(o->t, end) & TXP_BREAK) {
                line(o, ".bp");
                o->after = 0;
            }
            if (is_row(o, pos)) {
                pos = table(o, pos);
                continue;
            }
            para(o, pos, end);
            pos = end + 1;
        }
        rc = io_wr_err(w);
        gss_free(o->sheet);
    }
    mem_pfree(o);
    return rc;
}

#endif
