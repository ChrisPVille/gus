/* wrrtfo.c -- writing RTF (WR-32): plain RTF 1.5, which every word processor
 * reads. Formats are said twice, by the style and directly, as programs
 * expect it; wrrtf.c reads the result back as the document it was. */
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
    u16 cols;                   /* of the table at hand, 0 = none */
    u16 count[3];               /* items of numbered lists, by level */
} Out;

static void word(Out *o, const char *name, i32 n)
{
    io_putc(o->w, '\\');
    io_puts(o->w, name);
    io_put_i32(o->w, n);
}

static void twips(Out *o, const char *name, PrLen v)
{
    word(o, name, (i32)((v + (v < 0 ? -25 : 25)) / 50));
}

/* A tag like {u+0141} goes out as the character: its length, or 0. */
static u16 put_tag(Out *o, const u8 *s, u16 n)
{
    u32 u;

    n = (u16)ch_tag(s, n, &u);
    if (n == 0)
        return 0;
    if (u >= 0x10000UL) {       /* in two halves, as numbers of 16 bits */
        u -= 0x10000UL;
        io_printf(o->w, "\\u%ld?", (long)(u >> 10) + 0xD800L - 0x10000L);
        u = 0xDC00UL + (u & 0x3FF);
    }
    io_printf(o->w, "\\u%ld?", u < 0x8000UL ? (long)u : (long)u - 0x10000L);
    return n;
}

static void text(Out *o, const u8 *s, u16 n)
{
    char hex[6];
    u16 k;

    for (; n > 0; n--, s++) {
        if (*s == '{' && (k = put_tag(o, s, n)) > 0) {
            s += k - 1;
            n = (u16)(n - k + 1);
        } else if (*s == '\\' || *s == '{' || *s == '}') {
            io_putc(o->w, '\\');
            io_putc(o->w, *s);
        } else if (*s == '\t') {
            io_puts(o->w, "\\tab ");
        } else if (*s >= 0x80) {
            gus_fmt(hex, sizeof hex, "\\'%02x", (unsigned)*s);
            io_puts(o->w, hex);
        } else if (*s >= 32) {
            io_putc(o->w, *s);
        }
    }
}

static void str(Out *o, const char *s)
{
    text(o, (const u8 *)s, (u16)strlen(s));
}

/* ================= the head of the file ================= */

/* Formats of a style: of paragraphs, then of characters. */
static void para_format(Out *o, const GssPrint *p, u16 pattr)
{
    static const char *const align[] = { "\\ql", "\\qr", "\\qc", "\\qj" };
    int a = p->align == PR_ALIGN_RIGHT ? 1 : p->align == PR_ALIGN_CENTER ? 2
            : p->align == PR_ALIGN_JUSTIFY ? 3 : 0;

    switch (pattr & TXP_ALIGN) {
    case TXP_ALIGN_LEFT:
        a = 0;
        break;
    case TXP_ALIGN_CENTER:
        a = 2;
        break;
    case TXP_ALIGN_RIGHT:
        a = 1;
        break;
    }
    io_puts(o->w, align[a]);
    if (p->indent_left)
        twips(o, "li", p->indent_left);
    if (p->indent_right)
        twips(o, "ri", p->indent_right);
    if (p->indent_first)
        twips(o, "fi", p->indent_first);
    if (p->space_before)
        twips(o, "sb", p->space_before);
    if (p->space_after)
        twips(o, "sa", p->space_after);
    if (p->keep_next || (pattr & TXP_KEEP))
        io_puts(o->w, "\\keepn");
    if (p->break_before || (pattr & TXP_BREAK))
        io_puts(o->w, "\\pagebb");
    if (p->widow_ctl)
        io_puts(o->w, "\\widctlpar");
}

static void char_format(Out *o, const GssPrint *p)
{
    const int family = p->font & ~(PR_F_BOLD | PR_F_ITALIC);

    word(o, "f", family == PR_HELV ? 1 : family == PR_COURIER ? 2 : 0);
    word(o, "fs", (p->size + 250) / 500);
    if (p->font & PR_F_BOLD)
        io_puts(o->w, "\\b");
    if (p->font & PR_F_ITALIC)
        io_puts(o->w, "\\i");
    io_putc(o->w, ' ');
}

/* The name other programs know a style by. */
static const char *style_label(int id, const char *name)
{
    static const char *const label[] = {
        "Normal", "heading 1", "heading 2", "heading 3", "heading 4",
        "List Bullet", "List Bullet 2", "List Bullet 3", "List Number",
        "List Number 2", "List Number 3", "Quote", "code", "caption",
        "Title"
    };

    return id < (int)GUS_COUNT(label) ? label[id] : name;
}

static void styles(Out *o)
{
    const int n = tx_style_count(o->tx);
    const char *name;
    const GssPrint *p;
    int i;

    io_puts(o->w, "{\\stylesheet");
    for (i = 0; i < n; i++) {
        name = tx_style_name(o->tx, i);
        p = gss_print(o->sheet, name);
        io_putc(o->w, '{');
        word(o, "s", i);
        para_format(o, p, 0);
        char_format(o, p);
        str(o, style_label(i, name));
        io_puts(o->w, ";}");
        io_puts(o->w, o->nl);
    }
    io_puts(o->w, "}");
    io_puts(o->w, o->nl);
}

static void field(Out *o, const char *inst, const char *shown)
{
    io_puts(o->w, "{\\field{\\*\\fldinst ");
    str(o, inst);
    io_puts(o->w, "}{\\fldrslt ");
    str(o, shown);
    io_puts(o->w, "}}");
}

/* One part of a header, with the & fields of gusprint.h. */
static void head_part(Out *o, const char *s)
{
    int k;
    u32 u;

    for (; *s; s++) {
        if (*s != '&' || s[1] == 0) {
            k = ch_tag((const u8 *)s, (u16)strlen(s), &u);
            text(o, (const u8 *)s, (u16)GUS_MAX(k, 1));
            s += GUS_MAX(k, 1) - 1;
            continue;
        }
        switch (*++s) {
        case 'p':
            field(o, "PAGE", "1");
            break;
        case 'P':
            field(o, "NUMPAGES", "1");
            break;
        case 'd':
            field(o, "DATE", "");
            break;
        case 't':
            field(o, "TITLE", o->page.title);
            break;
        case '&':
            io_putc(o->w, '&');
            break;
        }
    }
}

static void head(Out *o, const char *name, char part[3][48], int font,
                 PrLen size)
{
    const PrLen wide = o->page.width - o->page.left - o->page.right;
    GssPrint p;
    int i;

    if (!part[0][0] && !part[1][0] && !part[2][0])
        return;
    memset(&p, 0, sizeof p);
    p.font = (u8)font;
    p.size = size;
    io_puts(o->w, "{\\");
    io_puts(o->w, name);
    io_puts(o->w, "\\pard\\plain\\ql");
    twips(o, "tqc\\tx", wide / 2);
    twips(o, "tqr\\tx", wide);
    char_format(o, &p);
    for (i = 0; i < 3; i++) {
        if (i > 0)
            io_puts(o->w, "\\tab ");
        head_part(o, part[i]);
    }
    io_puts(o->w, "\\par}");
    io_puts(o->w, o->nl);
}

static void begin(Out *o)
{
    const PrPage *p = &o->page;
    const char *s;

    io_puts(o->w, "{\\rtf1\\ansi\\ansicpg1252\\deff0{\\fonttbl"
            "{\\f0\\froman Times New Roman;}{\\f1\\fswiss Arial;}"
            "{\\f2\\fmodern Courier New;}}");
    io_puts(o->w, o->nl);
    styles(o);
    io_puts(o->w, "{\\info");
    if ((s = tx_prop_get(o->tx, "title")) != NULL) {
        io_puts(o->w, "{\\title ");
        str(o, s);
        io_putc(o->w, '}');
    }
    if ((s = tx_prop_get(o->tx, "author")) != NULL) {
        io_puts(o->w, "{\\author ");
        str(o, s);
        io_putc(o->w, '}');
    }
    io_putc(o->w, '}');
    io_puts(o->w, o->nl);
    twips(o, "paperw", p->width);
    twips(o, "paperh", p->height);
    twips(o, "margl", p->left);
    twips(o, "margr", p->right);
    twips(o, "margt", p->top);
    twips(o, "margb", p->bottom);
    twips(o, "headery", p->header_y);
    twips(o, "footery", p->footer_y);
    if (p->landscape)
        io_puts(o->w, "\\landscape");
    if (p->first_page != 1)
        word(o, "pgnstart", p->first_page);
    io_puts(o->w, o->nl);
    head(o, "header", o->page.header, p->header_font, p->header_size);
    head(o, "footer", o->page.footer, p->footer_font, p->footer_size);
}

/* ================= paragraphs ================= */

static void put_field(Out *o, u32 at, u16 n)
{
    static const char *const known[][3] = {
        { "page", "PAGE", "1" }, { "pages", "NUMPAGES", "1" },
        { "date", "DATE", "" }, { "title", "TITLE", "" },
        { "author", "AUTHOR", "" }
    };
    char code[64], inst[90], shown[70];
    u16 i;

    n = GUS_MIN(n, (u16)(sizeof code - 1));
    code[tx_read(o->t, at, (u8 *)code, n)] = 0;
    if (strncmp(code, "merge ", 6) == 0) {
        gus_fmt(inst, sizeof inst, "MERGEFIELD \"%s\"", code + 6);
        gus_fmt(shown, sizeof shown, "\xAB%s\xBB", code + 6);
        field(o, inst, shown);
        return;
    }
    for (i = 0; i < GUS_COUNT(known); i++)
        if (strcmp(code, known[i][0]) == 0) {
            field(o, known[i][1], i == 3 ? o->page.title : known[i][2]);
            return;
        }
}

/* Characters from .. to-1 of a paragraph. */
static void runs(Out *o, u32 from, u32 to)
{
    static const struct {
        u16 bit;
        const char *name;
    } mark[] = {
        { TXA_BOLD, "\\b" }, { TXA_ITALIC, "\\i" }, { TXA_UNDER, "\\ul" },
        { TXA_STRIKE, "\\strike" }, { TXA_SUPER, "\\super" },
        { TXA_SUB, "\\sub" }, { TXA_MONO, "\\f2" }
    };
    u8 buf[128];
    u16 skip, n, attr, i;
    int note = 0;

    while (from < to) {
        n = wr_run(o->t, from, buf, (u16)GUS_MIN(to - from, sizeof buf),
                   &attr, &skip);
        if (n == 0)
            break;
        if (attr & TXA_FIELD)   /* whole, however long */
            n = wr_part(o->t, from, to, TXA_FIELD);
        if (note && (!(attr & TXA_NOTE) || (attr & TXA_NOTE_1))) {
            io_putc(o->w, '}');
            note = 0;
        }
        if (!note && (attr & TXA_NOTE))
            io_puts(o->w, "{\\super\\chftn}{\\footnote\\pard\\plain\\ql"
                    "\\f0\\fs18 {\\super\\chftn} ");
        note = (attr & TXA_NOTE) != 0;
        io_putc(o->w, '{');
        for (i = 0; i < GUS_COUNT(mark); i++)
            if (attr & mark[i].bit)
                io_puts(o->w, mark[i].name);
        if (attr & 0x7F)
            io_putc(o->w, ' ');
        if (attr & TXA_FIELD)
            put_field(o, from, n);
        else
            text(o, buf + skip, (u16)(n - skip));
        io_putc(o->w, '}');
        from += n;
    }
    if (note)
        io_putc(o->w, '}');
}

/* The marker of a list item, for programs that know lists and for those that
 * do not. */
static void marker(Out *o, u16 style)
{
    const int number = style >= TXS_OL;
    const u16 level = (u16)(style - (number ? TXS_OL : TXS_LI));
    u16 i;

    if (style < TXS_LI || style > TXS_OL3) {
        memset(o->count, 0, sizeof o->count);
        return;
    }
    for (i = (u16)(level + 1); i < 3; i++)
        o->count[i] = 0;
    if (!number) {
        o->count[level] = 0;
        io_puts(o->w, "{\\pntext\\'95\\tab}{\\*\\pn\\pnlvlblt\\pnindent360"
                "{\\pntxtb\\'95}}");
        return;
    }
    io_puts(o->w, "{\\pntext ");
    io_put_u32(o->w, ++o->count[level]);
    io_puts(o->w, ".\\tab}{\\*\\pn\\pnlvlbody\\pndec\\pnstart1"
            "\\pnindent360{\\pntxta .}}");
}

/* Columns of the table whose first row is at pos. */
static u16 columns(const Out *o, u32 pos)
{
    const u32 len = tx_len(o->t);
    u16 most = 1, n, attr, got, i;
    u8 buf[128];

    while (pos < len &&
           WR_IS_ROW(tx_para_attr(o->t, pos) & TXP_STYLE)) {
        for (n = 1; (got = tx_run(o->t, pos, buf, sizeof buf, &attr)) > 0 &&
                    buf[0] != '\n'; pos += got)
            for (i = 0; i < got; i++)
                if (buf[i] == '\t' && !(attr & TXA_NOTE))
                    n++;
        most = GUS_MAX(most, n);
        pos++;
    }
    return GUS_MIN(most, 60);
}

/* End of the cell that starts at pos: its tab, or `end`. */
static u32 cell_end(const Out *o, u32 pos, u32 end)
{
    while (pos < end && (tx_char(o->t, pos) != '\t' ||
                         (tx_attr(o->t, pos) & TXA_NOTE)))
        pos++;
    return pos;
}

static void row(Out *o, u32 pos, u32 end, u16 pattr, const GssPrint *p)
{
    const PrLen wide = o->page.width - o->page.left - o->page.right;
    const u16 style = pattr & TXP_STYLE;
    u16 i;
    u32 to;

    if (o->cols == 0)
        o->cols = columns(o, pos);
    io_puts(o->w, "\\trowd\\trgaph80");
    if (style == TXS_TH)
        io_puts(o->w, "\\trhdr");
    for (i = 1; i <= o->cols; i++) {
        io_puts(o->w, "\\clbrdrt\\brdrs\\clbrdrl\\brdrs\\clbrdrb\\brdrs"
                "\\clbrdrr\\brdrs");
        twips(o, "cellx", wide / o->cols * i);
    }
    io_puts(o->w, o->nl);
    if (pattr & TXP_BREAK)
        io_puts(o->w, "\\page");
    for (i = 0; i < o->cols; i++) {
        to = cell_end(o, pos, end);
        io_puts(o->w, "\\pard\\plain\\intbl");
        word(o, "s", style);
        para_format(o, p, (u16)(pattr & ~TXP_BREAK));
        char_format(o, p);
        runs(o, pos, to);
        io_puts(o->w, "\\cell");
        io_puts(o->w, o->nl);
        pos = to < end ? to + 1 : end;
    }
    io_puts(o->w, "\\row");
    io_puts(o->w, o->nl);
}

static void para(Out *o, u32 pos, u32 end)
{
    const u16 pattr = tx_attr(o->t, end), style = pattr & TXP_STYLE;
    const char *name = tx_style_name(o->tx, style);
    const GssPrint *p = gss_print(o->sheet, name != NULL ? name : "p");

    if (WR_IS_ROW(style)) {
        row(o, pos, end, pattr, p);
        return;
    }
    o->cols = 0;
    io_puts(o->w, "\\pard\\plain");
    word(o, "s", style);
    para_format(o, p, pattr);
    char_format(o, p);
    marker(o, style);
    runs(o, pos, end);
    io_puts(o->w, "\\par");
    io_puts(o->w, o->nl);
}

int wr_rtf_save(const TxDoc *tx, IoWr *w, int crlf)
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
        for (pos = 0; pos < tx_len(o->t) && io_wr_err(w) == GE_OK;
             pos = end + 1) {
            end = tx_para_end(o->t, pos);
            para(o, pos, end);
        }
        io_puts(w, "}");
        io_puts(w, o->nl);
        rc = io_wr_err(w);
        gss_free(o->sheet);
    }
    mem_pfree(o);
    return rc;
}

#endif
