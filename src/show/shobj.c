/* shobj.c -- charts and tables of a workbook in the outline (SH-9): one line
 * that can be read, "[Chart: bar, Kilograms, 4 values]". Enter on it asks what
 * the chart or table is to be; where there is no dialog for that, or with
 * Object Source in the View menu, the words themselves are shown and edited. */
#include "sh_int.h"
#include "guschart.h"
#include "gusres.h"
#include <string.h>

/* Adds to a list with ", " or another text between. */
static void add(char *buf, u16 size, const char *between, const char *s)
{
    if (*s == 0)
        return;
    if (*buf)
        gus_strlcat(buf, between, size);
    gus_strlcat(buf, s, size);
}

/* How many values there are in "35;80;110". */
static u16 count(const char *s)
{
    u16 n = (u16)(*s != 0);

    for (; *s; s++)
        n = (u16)(n + (*s == ';'));
    return n;
}

typedef struct Parts {
    char val[SH_OBJ_TEXT];
    char kind[12], title[40], names[40], where[60];
    u16 values;
} Parts;

/* What the words say, as far as the line has room for it. */
static void read_parts(Parts *p, const char *s)
{
    char key[16];
    char *q;

    memset(p, 0, sizeof *p);
    while (ch_next(&s, key, sizeof key, p->val, sizeof p->val) == 1) {
        if (strcmp(key, "kind") == 0) {
            gus_strlcpy(p->kind, p->val, sizeof p->kind);
        } else if (strcmp(key, "title") == 0) {
            gus_strlcpy(p->title, p->val, sizeof p->title);
        } else if (strcmp(key, "names") == 0) {
            add(p->names, sizeof p->names, "", p->val);
            for (q = p->names; *q; q++)
                if (*q == ';')
                    *q = '/';
        } else if (strcmp(key, "file") == 0 || strcmp(key, "sheet") == 0 ||
                   strcmp(key, "range") == 0 || strcmp(key, "chart") == 0) {
            add(p->where, sizeof p->where, " ", p->val);
        } else if (key[0] == 'v' && gus_isdigit((u8)key[1]) && key[2] == 0) {
            p->values = (u16)(p->values + count(p->val));
        }
    }
}

static void make_line(char *words, char *buf, u16 size)
{
    Parts *p = (Parts *)mem_palloc(sizeof *p);
    char no[30], text[150];
    const char *args = strchr(words, ' ');
    u16 n = (u16)(args != NULL ? (u16)(args - words) : strlen(words));
    const int chart = n == 5 && strncmp(words, "chart", 5) == 0;

    text[0] = 0;
    if (p != NULL && args != NULL &&
        (chart || (n == 5 && strncmp(words, "table", 5) == 0))) {
        read_parts(p, args + 1);
        if (chart) {
            add(text, sizeof text, ", ", p->kind[0] ? p->kind
                : p->where[0] ? "" : tui_str(STR_SH_L_BAR));
            add(text, sizeof text, ", ", p->title[0] ? p->title : p->names);
        }
        add(text, sizeof text, ", ", p->where);
        if (chart && p->values > 0) {
            gus_fmt(no, sizeof no, tui_str(STR_SH_L_VALUES),
                    (unsigned)p->values);
            add(text, sizeof text, ", ", no);
        }
        gus_fmt(buf, size, tui_str(chart ? STR_SH_L_CHART : STR_SH_L_TABLE),
                text);
    } else {
        gus_strlcpy(text, words, sizeof text);
        gus_fmt(buf, size, tui_str(STR_SH_L_OBJECT),
                text[0] ? text : tui_str(STR_SH_L_EMPTY));
    }
    mem_pfree(p);
}

/* For WrKind: 0 if the words are to be seen. */
int sh_obj_line(WrWin *w, u32 pos, int line, char *buf, u16 size)
{
    const TxDoc *tx = w->d->tx;
    char *words;

    if (line < 0)               /* typing into an empty one: its words */
        (void)sh_source((ShWin *)(void *)w, 1);
    if (((const ShWin *)(const void *)w)->source)
        return 0;
    if (buf == NULL)
        return 1;
    buf[0] = 0;
    words = (char *)mem_palloc(SH_OBJ_TEXT);
    if (words != NULL) {
        (void)wr_para_text(tx, pos, words, SH_OBJ_TEXT);
        make_line(words, buf, size);
        mem_pfree(words);
    }
    return 1;
}

/* Shows the words of all objects of the window, or a line that tells it. */
int sh_source(ShWin *w, int on)
{
    w->source = (u8)on;
    sh_view(w, SV_OUTLINE);
    ed_set_sheet(w->w.v, w->w.d->sheet);
    return GE_OK;
}

/* Enter on an object. */
int sh_obj_edit(ShWin *w)
{
    int rc = GE_FORMAT;
#ifdef GUS_FULL
    char type[8];
    const u32 pos = tx_para_start(w->w.d->tx->text, ed_pos(w->w.v));

    if (!wr_can_edit(&w->w))
        return GE_PERM;
    (void)wr_para_text(w->w.d->tx, pos, type, sizeof type);
    if (type[0] == 0 || strncmp(type, "chart ", 6) == 0 ||
        strcmp(type, "chart") == 0)
        rc = sh_chart(w);
    else if (strncmp(type, "table ", 6) == 0 || strcmp(type, "table") == 0)
        rc = sh_table(w);
#endif
    /* Words no dialog can read, or of something else. */
    return rc == GE_FORMAT ? sh_source(w, 1) : rc;
}
