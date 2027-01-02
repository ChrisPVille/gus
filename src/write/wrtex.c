/* wrtex.c -- writing LaTeX (WR-32): the article class with longtable, which is
 * part of LaTeX, and some commands of its own that the file itself defines
 * (docs/formats/tex.md). */
#include "wr_int.h"
#include "guschar.h"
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
    u8 kind[3];                 /* lists that are open: TXS_LI or TXS_OL */
    u8 depth;
    u8 code;                    /* every blank counts */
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

/* A command that sets a length, in big points. */
static void length(Out *o, const char *name, PrLen v)
{
    const u32 u = (u32)(v < 0 ? -v : v);

    io_printf(o->w, "\\setlength{\\%s}{%s%lu.%03lubp}", name,
              v < 0 ? "-" : "", (unsigned long)(u / 1000),
              (unsigned long)(u % 1000));
    nl(o);
}

/* ================= text ================= */

/* A tag like {u+0141} for a letter of Latin that TeX can make: its length. Else
 * 0, and it stays as it is. */
static u16 put_tag(Out *o, const u8 *s, u16 n)
{
    static const char accent[] = "=uk'^.v c~Hr";
    char cmd[8];
    u8 c, mark, printed;
    u32 u;

    n = (u16)ch_tag(s, n, &u);
    if (n > 0 && u == '{') {
        puts_(o, "\\{");
        return n;
    }
    if (n == 0 || (c = ch_latin(u, &mark, &printed)) == 0)
        return 0;
    if (mark == CH_A_DOTLESS)
        puts_(o, "\\i{}");
    else if (mark == CH_A_STROKE && (c == 'L' || c == 'l'))
        puts_(o, c == 'L' ? "\\L{}" : "\\l{}");
    else if (mark == CH_A_STROKE && (c == 'D' || c == 'd'))
        puts_(o, c == 'D' ? "\\DJ{}" : "\\dj{}");
    else if (mark < sizeof accent && mark != CH_A_STROKE) {
        gus_fmt(cmd, sizeof cmd, c == 'i' || c == 'j' ? "\\%c{\\%c}"
                : "\\%c{%c}", accent[mark - 1], c);
        puts_(o, cmd);
    } else
        return 0;
    return n;
}

static void text(Out *o, const u8 *s, u16 n)
{
    static const struct {
        char c;
        const char *s;
    } sign[] = {
        { '\\', "\\textbackslash{}" }, { '{', "\\{" }, { '}', "\\}" },
        { '#', "\\#" }, { '$', "\\$" }, { '%', "\\%" }, { '&', "\\&" },
        { '_', "\\_" }, { '^', "\\textasciicircum{}" },
        { '~', "\\textasciitilde{}" }, { '"', "\\textquotedbl{}" },
        { '`', "\\textasciigrave{}" }, { '\t', "\\quad{}" },
        { '-', "-{}" }, { '\'', "'{}" }, { '\x95', "\\textbullet{}" },
        /* inputenc has these for formulas only. */
        { '\xAC', "\\textlnot{}" }, { '\xB1', "\\textpm{}" },
        { '\xB2', "\\texttwosuperior{}" },
        { '\xB3', "\\textthreesuperior{}" }, { '\xB5', "\\textmu{}" },
        { '\xB9', "\\textonesuperior{}" }, { '\xD7', "\\texttimes{}" },
        { '\xF7', "\\textdiv{}" }
    };
    u16 i, k;
    char c;

    for (k = 0; k < n; k++) {
        c = (char)s[k];
        if (c == ' ') {
            if (o->code)
                puts_(o, "\\ ");
            else if (o->col > 70)
                nl(o);
            else
                puts_(o, " ");
            continue;
        }
        if (c == '{' && (i = put_tag(o, s + k, (u16)(n - k))) > 0) {
            k = (u16)(k + i - 1);
            continue;
        }
        for (i = 0; i < GUS_COUNT(sign) && sign[i].c != c; i++)
            ;
        /* Two of these in a row would be another character. */
        if ((c == '-' || c == '\'') && (k + 1 >= n || (char)s[k + 1] != c))
            i = GUS_COUNT(sign);
        if (i < GUS_COUNT(sign)) {
            puts_(o, sign[i].s);
        } else if ((u8)c >= 32) {
            io_putc(o->w, c == 127 || ((u8)c >= 128 && !ch_has(CH_UTF8, (u8)c))
                              ? '?' : (u8)c);
            o->col++;
        }
    }
}

static void str(Out *o, const char *s)
{
    text(o, (const u8 *)s, (u16)strlen(s));
}

static void put_field(Out *o, u32 at, u16 n)
{
    char code[64];

    n = GUS_MIN(n, (u16)(sizeof code - 1));
    code[tx_read(o->t, at, (u8 *)code, n)] = 0;
    if (strcmp(code, "page") == 0) {
        puts_(o, "\\thepage{}");
    } else if (strcmp(code, "pages") == 0) {
        puts_(o, "\\pageref{guslast}");
    } else if (strcmp(code, "date") == 0) {
        puts_(o, "\\today{}");
    } else if (strcmp(code, "title") == 0) {
        str(o, o->page.title);
    } else if (strcmp(code, "toc") == 0) {
        puts_(o, "\\tableofcontents{}");
    } else if (strncmp(code, "merge ", 6) == 0) {
        puts_(o, "\\guillemotleft{}");
        str(o, code + 6);
        puts_(o, "\\guillemotright{}");
    }
}

/* Characters from .. to-1 of a paragraph; without notes in a short form. */
static void runs(Out *o, u32 from, u32 to, int notes)
{
    static const struct {
        u16 bit;
        const char *s;
    } mark[] = {
        { TXA_BOLD, "\\textbf{" }, { TXA_ITALIC, "\\textit{" },
        { TXA_UNDER, "\\underline{" }, { TXA_STRIKE, "\\gusstrike{" },
        { TXA_SUPER, "\\textsuperscript{" }, { TXA_SUB, "\\gussub{" },
        { TXA_MONO, "\\texttt{" }
    };
    u8 buf[128];
    u16 skip, n, attr, i;
    int note = 0;

    while (from < to) {
        n = wr_run(o->t, from, buf, (u16)GUS_MIN(to - from, sizeof buf),
                   &attr, &skip);
        if (n == 0)
            break;
        if (attr & TXA_FIELD)
            n = wr_part(o->t, from, to, TXA_FIELD);
        if ((attr & TXA_NOTE) && !notes) {
            from += n;
            continue;
        }
        if (note && (!(attr & TXA_NOTE) || (attr & TXA_NOTE_1))) {
            puts_(o, "}");
            note = 0;
        }
        if (!note && (attr & TXA_NOTE))
            puts_(o, "\\footnote{");
        note = (attr & TXA_NOTE) != 0;
        for (i = 0; i < GUS_COUNT(mark); i++)
            if (attr & mark[i].bit)
                puts_(o, mark[i].s);
        if (attr & TXA_FIELD)
            put_field(o, from, n);
        else
            text(o, buf + skip, (u16)(n - skip));
        for (i = 0; i < GUS_COUNT(mark); i++)
            if (attr & mark[i].bit)
                puts_(o, "}");
        from += n;
    }
    if (note)
        puts_(o, "}");
}

/* ================= the head of the file ================= */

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
            puts_(o, "\\thepage{}");
            break;
        case 'P':
            puts_(o, "\\pageref{guslast}");
            break;
        case 'd':
            puts_(o, "\\today{}");
            break;
        case 't':
            str(o, o->page.title);
            break;
        case '&':
            puts_(o, "\\&");
            break;
        }
    }
}

static void head(Out *o, const char *name, char part[3][48])
{
    io_printf(o->w, "\\def\\@odd%s{\\small\\rlap{", name);
    head_part(o, part[0]);
    puts_(o, "}\\hfil ");
    head_part(o, part[1]);
    puts_(o, "\\hfil\\llap{");
    head_part(o, part[2]);
    puts_(o, "}}");
    io_printf(o->w, "\\let\\@even%s\\@odd%s", name, name);
    nl(o);
}

static void begin(Out *o)
{
    const PrPage *p = &o->page;
    const GssPrint *body = gss_print(o->sheet, "p");
    const int size = body->size >= PR_PT(12) ? 12
                     : body->size >= PR_PT(11) ? 11 : 10;

    io_printf(o->w, "\\documentclass[%dpt]{article}", size);
    nl(o);
    line(o, "\\usepackage[T1]{fontenc}");
    line(o, "\\usepackage[cp1252]{inputenc}");
    line(o, "\\usepackage{textcomp,longtable}");
    if ((body->font & ~3) == PR_HELV)
        line(o, "\\renewcommand{\\familydefault}{\\sfdefault}");
    length(o, "paperwidth", p->width);
    length(o, "paperheight", p->height);
    line(o, "\\ifx\\pdfpagewidth\\undefined\\else"
            "\\pdfpagewidth=\\paperwidth\\pdfpageheight=\\paperheight\\fi");
    length(o, "oddsidemargin", p->left - PR_PT(72));
    length(o, "evensidemargin", p->left - PR_PT(72));
    length(o, "textwidth", p->width - p->left - p->right);
    length(o, "textheight", p->height - p->top - p->bottom);
    length(o, "headheight", PR_PT(14));
    length(o, "headsep", PR_PT(12));
    length(o, "topmargin", p->top - PR_PT(98));
    length(o, "footskip", p->bottom > p->footer_y ? p->bottom - p->footer_y
                                                  : PR_PT(24));
    length(o, "parindent", 0);
    length(o, "parskip", PR_PT(6));
    line(o, "\\setcounter{secnumdepth}{0}\\setcounter{tocdepth}{4}");
    line(o, "\\sloppy");
    line(o, "\\newcommand{\\gustitle}[1]{{\\centering\\LARGE\\bfseries "
            "#1\\par}\\bigskip}");
    line(o, "\\newcommand{\\guscaption}[1]{{\\centering\\small\\itshape "
            "#1\\par}}");
    line(o, "\\newcommand{\\guscode}[1]{{\\parskip0pt\\raggedright"
            "\\ttfamily\\small #1\\par}}");
    line(o, "\\newcommand{\\gussub}[1]{\\raisebox{-.4ex}{\\scriptsize #1}}");
    line(o, "\\newcommand{\\gusstrike}[1]{\\leavevmode\\setbox0\\hbox{#1}"
            "\\rlap{\\vrule height.65ex depth-.55ex width\\wd0}\\box0 }");
    line(o, "\\makeatletter");
    io_puts(o->w, "\\def\\ps@gus{");
    head(o, "head", o->page.header);
    head(o, "foot", o->page.footer);
    line(o, "}");
    line(o, "\\makeatother");
    line(o, "\\pagestyle{gus}");
    line(o, "\\begin{document}");
    if (p->first_page != 1) {
        io_printf(o->w, "\\setcounter{page}{%d}", (int)p->first_page);
        nl(o);
    }
}

/* ================= paragraphs ================= */

/* Leaves lists until `depth` are open. */
static void close_lists(Out *o, u16 depth)
{
    while (o->depth > depth) {
        o->depth--;
        line(o, o->kind[o->depth] == TXS_OL ? "\\end{enumerate}"
                                            : "\\end{itemize}");
    }
}

/* Goes to the level of a list item, and begins that. */
static void item(Out *o, u16 style)
{
    const u8 kind = (u8)(style >= TXS_OL ? TXS_OL : TXS_LI);
    const u16 level = (u16)(style - kind + 1);

    close_lists(o, level);
    if (o->depth == level && o->kind[level - 1] != kind)
        close_lists(o, (u16)(level - 1));
    while (o->depth < level) {
        line(o, kind == TXS_OL ? "\\begin{enumerate}" : "\\begin{itemize}");
        o->kind[o->depth++] = kind;
        if (o->depth < level)
            line(o, "\\item[]");
    }
    puts_(o, "\\item{} ");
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
    u32 at, end, to;
    u16 cols = 1, i;
    PrLen w;
    int th;

    for (at = pos; is_row(o, at); at = tx_para_end(o->t, at) + 1) {
        i = row_cells(o, at);
        cols = GUS_MAX(cols, i);
    }
    cols = GUS_MIN(cols, 40);
    /* The space beside the columns is 12 points in all. */
    w = GUS_MAX(wide / cols - PR_PT(13), PR_PT(8));
    puts_(o, "\\begin{longtable}{|");
    for (i = 0; i < cols; i++)
        io_printf(o->w, "p{%lubp}|", (unsigned long)(w / 1000));
    line(o, "}\\hline");
    for (; is_row(o, pos); pos = end + 1) {
        end = tx_para_end(o->t, pos);
        th = (tx_attr(o->t, end) & TXP_STYLE) == TXS_TH;
        for (at = pos, i = 0; i < cols; i++) {
            to = cell_end(o, at, end);
            puts_(o, i > 0 ? " & " : "{}");
            puts_(o, th ? "\\raggedright\\bfseries " : "\\raggedright ");
            runs(o, at, to, 1);
            at = to < end ? to + 1 : end;
        }
        line(o, "\\tabularnewline\\hline");
    }
    line(o, "\\end{longtable}");
    return pos;
}

static void heading(Out *o, u16 level, u32 pos, u32 end)
{
    static const char *const name[] = {
        "\\section[{", "\\subsection[{", "\\subsubsection[{", "\\paragraph[{"
    };

    puts_(o, name[level]);
    runs(o, pos, end, 0);       /* for the table of contents */
    puts_(o, "}]{");
    runs(o, pos, end, 1);
    line(o, level == 3 ? "}\\leavevmode\\par" : "}");
}

static void para(Out *o, u32 pos, u32 end)
{
    const u16 pattr = tx_attr(o->t, end), style = pattr & TXP_STYLE;
    const u16 al = pattr & TXP_ALIGN;
    const char *close = "";

    if (style >= TXS_LI && style <= TXS_OL3)
        item(o, style);
    else
        close_lists(o, 0);
    if (style >= TXS_H1 && style <= TXS_H4) {
        heading(o, (u16)(style - TXS_H1), pos, end);
        nl(o);
        return;
    }
    if (al) {
        puts_(o, al == TXP_ALIGN_CENTER ? "{\\centering "
                 : al == TXP_ALIGN_RIGHT ? "{\\raggedleft "
                                         : "{\\raggedright ");
        close = "\\par}";
    }
    o->code = style == TXS_CODE;
    puts_(o, style == TXS_TITLE ? "\\gustitle{" : style == TXS_CAPTION
             ? "\\guscaption{" : style == TXS_CODE ? "\\guscode{"
             : style == TXS_QUOTE ? "\\begin{quote}" : "");
    if (pos == end)
        puts_(o, "\\leavevmode");
    runs(o, pos, end, 1);
    puts_(o, style == TXS_TITLE || style == TXS_CAPTION || style == TXS_CODE
             ? "}" : style == TXS_QUOTE ? "\\end{quote}" : "");
    o->code = 0;
    line(o, close);
    if (pattr & TXP_KEEP)
        line(o, "\\nopagebreak");
    nl(o);
}

int wr_tex_save(const TxDoc *tx, IoWr *w, int crlf)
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
        begin(o);
        for (pos = 0; pos < tx_len(o->t) && io_wr_err(w) == GE_OK; ) {
            end = tx_para_end(o->t, pos);
            if (tx_attr(o->t, end) & TXP_BREAK) {
                close_lists(o, 0);
                line(o, "\\newpage");
            }
            if (is_row(o, pos)) {
                close_lists(o, 0);
                pos = table(o, pos);
                nl(o);
                continue;
            }
            para(o, pos, end);
            pos = end + 1;
        }
        close_lists(o, 0);
        line(o, "\\label{guslast}");
        line(o, "\\end{document}");
        rc = io_wr_err(w);
        gss_free(o->sheet);
    }
    mem_pfree(o);
    return rc;
}

#endif
