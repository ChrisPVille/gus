/* wrstruc.c -- objects: paragraphs whose text says what is there and is not
 * for the reader; what the editor shows for them; and the commands of the
 * files that wrstruc.h lists. */
#include "wr_int.h"
#include "gusres.h"
#ifdef GUS_FULL
#include "wrext.h"
#endif
#include <string.h>

#define LINE 78                 /* cells of an object at most */
#define PIC_LINES 24            /* most lines of the box for a picture */

int wr_object(const TxDoc *tx, u16 pattr)
{
    const u16 id = pattr & TXP_STYLE;
    const char *s;

    if (id < TXS_USER || (s = tx_style_name(tx, id)) == NULL)
        return WO_NONE;
    switch (s[0]) {
    case 't':
        return strcmp(s, "table") == 0 ? WO_TABLE
             : strcmp(s, "toc") == 0 ? WO_TOC : WO_NONE;
    case 's':
        return strcmp(s, "section") == 0 ? WO_SECTION : WO_NONE;
    case 'i':
        return strcmp(s, "image") == 0 ? WO_IMAGE
             : strcmp(s, "index") == 0 ? WO_INDEX : WO_NONE;
    case 'o':
        return strcmp(s, "object") == 0 ? WO_OBJECT : WO_NONE;
    case 'c':
        return strcmp(s, "chapter") == 0 ? WO_CHAPTER : WO_NONE;
    }
    return WO_NONE;
}

int wr_toc_level(const TxDoc *tx, u16 pattr)
{
    const u16 id = pattr & TXP_STYLE;
    const char *s;

    if (id < TXS_USER || (s = tx_style_name(tx, id)) == NULL)
        return 0;
    return strncmp(s, "toc", 3) == 0 && s[3] >= '1' && s[3] <= '4' && s[4] == 0
           ? s[3] - '0' : 0;
}

/* Objects, and the lines of a table of contents or an index. */
int wr_made_style(const TxDoc *tx, u16 pattr)
{
    const char *s = tx_style_name(tx, pattr & TXP_STYLE);

    return wr_object(tx, pattr) != WO_NONE || wr_toc_level(tx, pattr) > 0 ||
           (s != NULL && (strcmp(s, "ix1") == 0 || strcmp(s, "ix2") == 0));
}

#ifdef GUS_FULL
#define ROWS_BACK 200           /* looked through for the start of a table */

/* Rows that come from a workbook, and the tables and lists of a document that
 * the program wrote (its property "made"). */
int wr_made_para(const TxDoc *tx, u32 pos)
{
    const TxStore *t = tx->text;
    char file[GUS_PATH_MAX];
    u16 i;

    if (tx_prop_get(tx, "made") != NULL)
        return 1;
    if (!tx_is_row(tx_para_attr(t, pos)))
        return 0;
    pos = tx_para_start(t, pos);
    for (i = 0; i < ROWS_BACK && pos > 0; i++) {
        pos = tx_para_start(t, pos - 1);
        if (!tx_is_row(tx_para_attr(t, pos)))
            return tx_is_table_def(tx, tx_para_attr(t, pos)) &&
                   wr_link_file(tx, pos, file, sizeof file) != 0;
    }
    return 0;
}
#endif

int wr_object_part(const TxDoc *tx, u32 pos, int no, char *buf, u16 size)
{
    const TxStore *t = tx->text;
    u32 at = tx_para_start(t, pos), to;
    const u32 end = tx_para_end(t, pos);

    buf[0] = 0;
    for (;; no--) {
        to = tx_cell_end(t, at);
        if (no == 0)
            break;
        if (to >= end)
            return 0;
        at = to + 1;
    }
    buf[tx_read(t, at, (u8 *)buf, (u16)GUS_MIN(to - at, (u32)size - 1))] = 0;
    return 1;
}

/* ================= on the screen ================= */

/* "---- text ----" */
static void labelled(char *buf, u16 size, const char *text)
{
    char what[LINE];
    int n, k;

    gus_fmt(what, 72, " %s", text);
    gus_strlcat(what, " ", sizeof what);
    n = (int)strlen(what);
    k = GUS_MIN(LINE, (int)size - 1);
    memset(buf, SG_HLINE, (u16)k);
    buf[k] = 0;
    if (n < k)
        memcpy(buf + GUS_MIN(4, k - n), what, (u16)n);
}

static void section_line(const TxDoc *tx, u32 pos, char *buf, u16 size)
{
    static const u16 how[] = {
        STR_WR_SECT_PAGE, STR_WR_SECT_HERE, STR_WR_SECT_ODD, STR_WR_SECT_EVEN
    };
    char text[LINE], paper[SECT_PAGE_MAX];
    WrSect *s = (WrSect *)mem_palloc(sizeof *s);
    u16 n, i;

    buf[0] = 0;
    if (s == NULL)
        return;
    wr_sect_read(tx, pos, s);
    n = gus_fmt(text, sizeof text, tui_str(STR_WR_SECT_LINE),
                tui_str(how[s->sec.start & 3]));
    if (s->sec.cols > 1)
        n = (u16)(n + gus_fmt(text + n, (u16)(sizeof text - n),
                              tui_str(STR_WR_SECT_COLS),
                              (unsigned)s->sec.cols));
    if (s->has_page) {
        gus_strlcpy(paper, s->page, sizeof paper);
        for (i = 0; paper[i] && paper[i] != ' '; i++)
            ;
        paper[i] = 0;
        gus_fmt(text + n, (u16)(sizeof text - n), ", %s%s%s", paper,
                wr_page_word(s->page, "landscape") ? " " : "",
                wr_page_word(s->page, "landscape")
                ? tui_str(STR_WR_SECT_WIDE) : "");
    }
    labelled(buf, size, text);
    mem_pfree(s);
}

/* The box for a picture, in proportion: 10 cells to the inch by 6 lines. */
static int image_line(const TxDoc *tx, u32 pos, int line, char *buf, u16 size)
{
    char words[80], v[16], name[60];
    i32 w = 0, h = 0;
    int cells, lines, n;

    (void)wr_object_part(tx, pos, 0, words, sizeof words);
    if (tx_word_get(words, "w", v, sizeof v))
        w = tx_length(v);
    if (tx_word_get(words, "h", v, sizeof v))
        h = tx_length(v);
    if (w <= 0)
        w = 800;
    if (h <= 0)
        h = w * 3 / 4;
    cells = (int)GUS_MIN(w * 5 / 127, (i32)LINE);
    lines = (int)GUS_MIN(h * 3 / 127, (i32)PIC_LINES);
    cells = GUS_MAX(cells, 12);
    lines = GUS_MAX(lines, 3);
    if (buf == NULL)
        return lines;
    cells = GUS_MIN(cells, (int)size - 1);
    memset(buf, line == 0 || line == lines - 1 ? SG_HLINE : ' ', (u16)cells);
    buf[cells] = 0;
    buf[0] = (char)(line == 0 ? SG_ULCORNER : line == lines - 1
                    ? SG_LLCORNER : SG_VLINE);
    buf[cells - 1] = (char)(line == 0 ? SG_URCORNER : line == lines - 1
                            ? SG_LRCORNER : SG_VLINE);
    if (line == lines / 2) {
        (void)wr_object_part(tx, pos, 1, name, sizeof name);
        n = GUS_MIN((int)strlen(name), cells - 2);
        memcpy(buf + (cells - n) / 2, name, (u16)n);
    }
    return lines;
}

int wr_object_line(void *ctx, EdView *v, const char *style, u32 pos, int line,
                   char *buf, u16 size)
{
    WrWin *w = (WrWin *)ctx;
    const TxDoc *tx = w->d->tx;
    char words[40];

    (void)v;
    if (strcmp(style, WR_OBJECT) == 0 && w->d->kind->object != NULL)
        return w->d->kind->object(w, pos, line, buf, size);
    if (strcmp(style, WR_OBJECT) == 0)
        return wr_chart_line(w, pos, line, buf, size);
    if (strcmp(style, "image") == 0)
        return image_line(tx, pos, line, buf, size);
    if (strcmp(style, "section") == 0) {
        if (buf != NULL)
            section_line(tx, pos, buf, size);
        return 1;
    }
    if (strcmp(style, "toc") != 0 && strcmp(style, "index") != 0)
        return 0;
    if (buf != NULL) {
        (void)wr_object_part(tx, pos, 0, words, sizeof words);
        labelled(buf, size, tui_str(style[0] == 't' ? STR_WR_TOC_LINE
                                    : strncmp(words, "end", 3) == 0
                                    ? STR_WR_INDEX_END : STR_WR_INDEX_LINE));
    }
    return 1;
}

/* ================= commands ================= */

/* Enter on an object, or the command for it. */
int wr_object_edit(WrWin *w)
{
    const u32 pos = ed_pos(w->v);

    switch (wr_object(w->d->tx, tx_para_attr(w->d->tx->text, pos))) {
#ifdef GUS_FULL
    case WO_SECTION:
        wr_section_dialog(w, pos, 0);
        return 1;
    case WO_IMAGE:
        wr_image_dialog(w, pos, 0);
        return 1;
    case WO_OBJECT:
        (void)tui_cmd(CMD_INSERT_LINK, NULL);
        return 1;
#endif
    case WO_TABLE:
        wr_table_dialog(w);
        return 1;
    case WO_TOC:
    case WO_INDEX:
        (void)wr_update_fields(w);
        return 1;
    }
    return 0;
}

int wr_struc_command(WrWin *w, u16 cmd, const TuiArg *arg)
{
    int rc;

    if (w->d->kind != &wr_kind)     /* the slides of Show have other ways */
        return cmd >= CMD_INSERT_TABLE && cmd <= CMD_TABLE_TOTEXT
               ? wr_table_command(w, cmd, arg) : GE_UNSUPPORTED;
    switch (cmd) {
    case CMD_OBJECT_EDIT:
        if (!wr_object_edit(w))
            tui_status_msg(tui_str(STR_WR_NO_OBJECT));
        return GE_OK;
#ifdef GUS_FULL
    case CMD_INSERT_SECTION:
        wr_section_dialog(w, 0, 1);
        return GE_OK;
    case CMD_INSERT_IMAGE:
        wr_image_dialog(w, 0, 1);
        return GE_OK;
#endif
    }
    rc = wr_table_command(w, cmd, arg);
    if (rc == GE_UNSUPPORTED)
        rc = wr_field_command(w, cmd, arg);
    /* On DOS this would be read from the disk for every command that Write does
     * not know. */
    if (rc == GE_UNSUPPORTED && (cmd == CMD_VIEW_OUTLINE || w->outl != NULL))
        rc = wr_outline_command(w, cmd, arg);
    return rc;
}

u8 wr_struc_state(WrWin *w, u16 cmd)
{
    const int edit = !doc_read_only(w->d->doc);
    u16 pattr = 0;
    int on = edit;

    /* Looking for the paragraph is dear, and menus ask about each item. */
    if (cmd == CMD_OBJECT_EDIT || cmd == CMD_TABLE_SETUP ||
        cmd == CMD_TABLE_SORT || cmd == CMD_TABLE_TOTEXT ||
        cmd == CMD_INSERT_TABLE || cmd == CMD_TABLE_FROMTEXT)
        pattr = tx_para_attr(w->d->tx->text, ed_pos(w->v));

    switch (cmd) {
    case CMD_TABLE_SETUP:
    case CMD_TABLE_SORT:
    case CMD_TABLE_TOTEXT:
        on = edit && tx_is_row(pattr);
        break;
    case CMD_INSERT_TABLE:
    case CMD_TABLE_FROMTEXT:
        on = edit && !tx_is_row(pattr);
        break;
    case CMD_VIEW_OUTLINE:
        if (w->d->kind != &wr_kind)
            return TUI_CS_UNKNOWN;
        return (u8)(TUI_CS_ENABLED | (wr_outlining(w) ? TUI_CS_CHECKED : 0));
    case CMD_OBJECT_EDIT:
        on = edit && wr_object(w->d->tx, pattr) != WO_NONE;
        break;
    case CMD_INSERT_SECTION:
    case CMD_INSERT_IMAGE:
    case CMD_INSERT_TOC:
    case CMD_INSERT_INDEX:
    case CMD_INSERT_ENTRY:
    case CMD_INSERT_BOOKMARK:
    case CMD_INSERT_REF:
    case CMD_DOC_UPDATE:
        break;
    default:
        return TUI_CS_UNKNOWN;
    }
    if (w->d->kind != &wr_kind && (cmd < CMD_INSERT_TABLE ||
                                   cmd > CMD_TABLE_TOTEXT))
        return TUI_CS_UNKNOWN;
    return (u8)(on ? TUI_CS_ENABLED : 0);
}
