/* edtag.c -- Show Marks: the tags of the formatting in the text
 * (docs/phase2a/lastline.md, section 13).
 *
 * A tag stands where the formatting changes and names what holds from there
 * on: "b", "bi", "su", or "/" for none. Each line begins without, so that one
 * in which a run goes on begins with its tag. Tags are cells of the line and
 * nothing else: they are worked out again wherever cells are counted, and only
 * while marks are shown. A tag belongs to the character behind it. */
#include "ed_int.h"
#include "guscore.h"
#include <string.h>

#define PIECE 64
#define TAGGED (TXA_BOLD | TXA_ITALIC | TXA_UNDER | TXA_MONO | TXA_STRIKE | \
                TXA_SUPER | TXA_SUB)

/* The tag between characters of these attributes; returns its cells. */
static int tag(u16 was, u16 attr, char *buf)
{
    int n = 0;
    char *p;

    attr &= TAGGED;
    if (attr == (u16)(was & TAGGED))
        return 0;
    if (attr == 0) {
        buf[n++] = '/';
        return n;
    }
    ed_letters(attr, buf);
    for (p = buf; *p; p++)
        if (*p != ' ')
            buf[n++] = *p;
    return n;
}

static int next_cell(int col, u8 ch)
{
    return ch == '\t' ? (col | 7) + 1 : col + 1;
}

/* As tx_wrap_line(), which see. */
u32 ed_tag_wrap(const EdView *v, u32 from, u16 first_width, u16 width,
                u16 *cells)
{
    u8 buf[PIECE];
    char t[10];
    u32 pos = from, brk = 0;    /* start of the last word that began */
    u16 attr, was = 0, n, i;
    int col = 0, used = 0, brk_used = 0, blank = 0, k, wide;

    *cells = 0;
    wide = from == 0 || tx_char(v->t, from - 1) == '\n' ? first_width : width;
    wide = GUS_MAX(wide, 1);
    while ((n = tx_run(v->t, pos, buf, PIECE, &attr)) > 0) {
        if (buf[0] == '\n') {
            *cells = (u16)used;
            return pos + 1;
        }
        k = tag(was, attr, t);
        was = attr;
        for (i = 0; i < n; i++, pos++, k = 0) {
            if (buf[i] == ' ' || buf[i] == '\t') {
                if (col < wide) {
                    if (k > 0)
                        used = GUS_MIN(col + k, wide);
                    col = next_cell(col + k, buf[i]);
                }
                blank = 1;
                continue;
            }
            if (blank) {
                brk = pos;
                brk_used = used;
                blank = 0;
            }
            if (col + k >= wide && pos > from) {
                *cells = (u16)(brk ? brk_used : used);
                return brk ? brk : pos;
            }
            col += k + 1;
            used = GUS_MIN(col, wide);
        }
    }
    return tx_len(v->t);
}

/* Cells before the character `to` of a line that starts at `from`. In front of
 * the tag there, for that is where a letter would go; but at the beginning of
 * the line behind it. */
int ed_tag_cells(const EdView *v, u32 from, u32 to, int room)
{
    u8 buf[PIECE];
    char t[10];
    u16 attr, was = 0, n, i;
    int col = 0;

    if (from == to) {
        if (tx_run(v->t, from, buf, 1, &attr) > 0 && buf[0] != '\n')
            col = tag(0, attr, t);
        return GUS_MIN(col, room);
    }
    while (from < to && col < room) {
        n = tx_run(v->t, from, buf, (u16)GUS_MIN(to - from, PIECE), &attr);
        if (n == 0)
            break;
        col += tag(was, attr, t);
        was = attr;
        for (i = 0; i < n; i++)
            col = next_cell(col, buf[i]);
        from += n;
    }
    return GUS_MIN(col, room);
}

/* The character from .. last at cell x of a line; on a tag the one behind. */
u32 ed_tag_pos(const EdView *v, u32 from, u32 last, int x)
{
    u8 buf[PIECE];
    char t[10];
    u16 attr, was = 0, n, i;
    int col = 0;

    while (from < last) {
        n = tx_run(v->t, from, buf, (u16)GUS_MIN(last - from, PIECE), &attr);
        if (n == 0)
            break;
        col += tag(was, attr, t);
        was = attr;
        for (i = 0; i < n; i++) {
            col = next_cell(col, buf[i]);
            if (col > x)
                return from + i;
        }
        from += n;
    }
    return last;
}

/* 1 if the character at pos, which has just been put in, moves tags along and
 * changes none. */
int ed_tag_same(const EdView *v, u32 pos)
{
    return ((tx_attr(v->t, pos - 1) ^ tx_attr(v->t, pos)) & TAGGED) == 0;
}

/* Paints the tag in front of characters with this attribute, if there is one.
 * flags: TUI_TA_SEL if they are selected. */
void ed_tag_paint(EdLine *l, u16 attr, int flags)
{
    char t[10];
    int n = tag(l->was, attr, t);

    l->was = attr;
    if (n == 0)
        return;
    l->tabs = 1;                /* not one cell a character */
    l->col += n;
    n = GUS_MIN(n, l->v->width - l->x);     /* not in the last column */
    if (n > 0)
        ed_put(l, (const u8 *)t, n,
               tui_text_attr((flags & TUI_TA_SEL) | TUI_TA_TAG));
}
