/* dkview.c -- the viewer (DK-4): shows any file read-only, as text or as
 * hexadecimal numbers. It is also the module "view", which takes the files
 * that no other module wants.
 *
 * The file is never read as a whole. A few pages of it are kept, and the
 * place in it is a byte offset: that of the first line on the screen. Going
 * back a line looks for the end of the line before.
 */
#include "gus.h"
#include "guscore.h"
#include "gusdoc.h"
#include "guschar.h"
#include "gusio.h"
#include "app_int.h"
#include "desk_int.h"
#include "gusres.h"
#include <string.h>

#define PAGE 2048U
#define PAGES 8                 /* kept: 16 KB */
#define NO_PAGE 0xFFFFFFFFUL
#define LINE_BYTES 4096U        /* a longer line is cut in pieces */
#define CHUNK 256
#define ROWS 128                /* lines on the largest screen */
#define HEAD 1                  /* row with the description */
#define HEX 16                  /* bytes in a row */

typedef struct View {
    TuiWin *win;
    char path[GUS_PATH_MAX];    /* what is read: the file or, if it is older
                                 * than what was saved, a copy */
    u8 copy;                    /* to be removed */
    char info[100];
    u32 size;
    MemH pages;
    u32 page[PAGES];            /* page number in each place */
    u16 stamp[PAGES], clock;    /* when it was used last */
    u32 at[ROWS + 1];           /* offsets of the rows and of what follows */
    u16 rows;
    u16 left;                   /* columns off the left border */
    u8 wrap, hex;
    u8 other;                   /* the code page of what is no UTF-8 */
    u8 told;                    /* linear mode: 1 + wrap and hex, and what */
    u32 told_from, told_to;     /* of the file it was told */
    u8 chunk[CHUNK + 4];        /* read from the pages, for a moment */
} View;

/* ================= the bytes ================= */

/* Reads a page of the file f into place k and closes it. What cannot be read
 * is shown as nothing. */
static void read_page(View *v, int k, u32 no, OsFile f)
{
    u8 *b = (u8 *)mem_lock(v->pages) + (u16)k * PAGE;
    u16 n = 0;
    i16 r;

    if (f >= 0) {
        if (no == 0 || os_seek(f, (i32)(no * PAGE), OS_SEEK_SET) >= 0)
            while (n < PAGE && no * PAGE + n < v->size &&
                   (r = os_read(f, b + n, (u16)(PAGE - n))) > 0)
                n = (u16)(n + r);
        os_close(f);
    }
    memset(b + n, 0, PAGE - n);
    mem_unlock(v->pages);
    v->page[k] = no;
}

/* Place of a page, reading it if necessary. */
static int find_page(View *v, u32 no)
{
    int k, old = 0;

    v->clock++;
    for (k = 0; k < PAGES; k++) {
        if (v->page[k] == no) {
            v->stamp[k] = v->clock;
            return k;
        }
        if ((u16)(v->clock - v->stamp[k]) > (u16)(v->clock - v->stamp[old]))
            old = k;
    }
    /* Not kept open: on DOS an open file must not be deleted, and there
     * are few handles. */
    read_page(v, old, no, os_open(v->path, OS_RD));
    v->stamp[old] = v->clock;
    return old;
}

/* Copies up to n bytes from an offset. Returns how many there are. */
static u16 fetch(View *v, u32 off, u8 *buf, u16 n)
{
    u16 done = 0, in, k;
    int place;

    if (off >= v->size)
        return 0;
    if (n > v->size - off)
        n = (u16)(v->size - off);
    while (done < n) {
        place = find_page(v, off / PAGE);
        in = (u16)(off % PAGE);
        k = (u16)(PAGE - in);
        k = (u16)GUS_MIN(n - done, (int)k);
        memcpy(buf + done, (const u8 *)mem_lock(v->pages) +
               (u16)place * PAGE + in, k);
        mem_unlock(v->pages);
        done = (u16)(done + k);
        off += k;
    }
    return n;
}

/* ================= lines ================= */

/* Column after character c at column x. */
static int advance(int x, u8 c)
{
    return c == '\t' ? (x | 7) + 1 : c == '\r' ? x : x + 1;
}

/* The character at p, of which n bytes are at hand; returns the bytes it
 * takes. more: the file goes on behind them; 0: that is needed. What GUS has not
 * is a '?'. */
static u16 get_char(const View *v, const u8 *p, u16 n, int more, u8 *c)
{
    u32 u;
    int k;

    *c = *p;
    if (*p < 0x80)
        return 1;
    k = ch_get_utf8(p, (int)GUS_MIN(n, 4), &u);
    if (k == 0 && more)
        return 0;
    if (k <= 0) {
        *c = io_other_char(v->other, *p);
        return 1;
    }
    *c = ch_from_unicode(u);
    if (*c == 0)
        *c = (u8)(u == 0xFEFF ? ' ' : '?');
    return (u16)k;
}

/* Start of the line after the one that starts at off (which is < size). */
static u32 next_line(View *v, u32 off)
{
    int width = tui_win_width(v->win), x = 0;
    u16 n, i, k, space = 0;
    u32 from = off;
    u8 c;

    if (v->hex)
        return off + HEX;
    if (v->wrap) {
        n = fetch(v, off, v->chunk, CHUNK);
        for (i = 0; i < n; i = (u16)(i + k)) {
            k = get_char(v, v->chunk + i, (u16)(n - i), 0, &c);
            if (c > ' ') {
                x++;
            } else {
                if (c == '\n')
                    return off + i + 1;
                x = advance(x, c);
            }
            if (x > width)
                return off + (space ? space : GUS_MAX(i, 1));
            if (c == ' ' || c == '\t')
                space = (u16)(i + 1);
        }
        return off + n;
    }
    while (off - from < LINE_BYTES &&
           (n = fetch(v, off, v->chunk, CHUNK)) > 0) {
        for (i = 0; i < n; i++)
            if (v->chunk[i] == '\n')
                return off + i + 1;
        off += n;
    }
    return off;
}

/* Start of the line before the one that starts at off. */
static u32 prev_line(View *v, u32 off)
{
    u32 end, at, next, low;
    u16 n, i;

    if (off == 0)
        return 0;
    if (v->hex)
        return off > HEX ? off - HEX : 0;
    end = off - 1;              /* the '\n' of the line looked for */
    low = end > LINE_BYTES ? end - LINE_BYTES : 0;
    at = low;
    while (end > low) {
        n = (u16)GUS_MIN(end - low, CHUNK);
        n = fetch(v, end - n, v->chunk, n);
        for (i = n; i > 0 && v->chunk[i - 1] != '\n'; i--)
            ;
        if (i > 0) {
            at = end - n + i;
            break;
        }
        end -= n;
        if (n == 0)
            break;
    }
    /* Of a line shown in pieces the last one. */
    while ((next = next_line(v, at)) < off)
        at = next;
    return at;
}

/* Finds the lines on the screen from row i on, whose start is known. */
static void layout_from(View *v, u16 i)
{
    for (; i < v->rows; i++)
        v->at[i + 1] = v->at[i] < v->size ? next_line(v, v->at[i])
                                          : v->size;
    tui_win_vscroll(v->win, v->at[0],
                    v->at[0] == 0 && v->at[v->rows] >= v->size ? 0 :
                    v->size);
}

static void layout(View *v)
{
    int h = tui_win_height(v->win) - HEAD;

    v->rows = (u16)GUS_MAX(GUS_MIN(h, ROWS), 1);
    layout_from(v, 0);
}

static void show(View *v, u32 top)
{
    v->at[0] = top;
    layout(v);
    tui_win_invalidate(v->win, 0, HEAD, 0, 0);
}

static void go_end(View *v)
{
    u32 at = v->size;
    u16 i;

    if (v->hex)
        at = (at + HEX - 1) / HEX * HEX;
    for (i = 0; i < v->rows; i++)
        at = prev_line(v, at);
    show(v, at);
}

/* Down by up to a screen; the last line stays at the bottom. */
static void scroll_down(View *v, int n)
{
    if (v->at[v->rows] >= v->size)
        return;
    memmove(v->at, v->at + n, (u16)((v->rows + 1 - n) * sizeof v->at[0]));
    layout_from(v, (u16)(v->rows - n));
    if (n > 1 && v->at[v->rows - 1] >= v->size)
        go_end(v);
    else if (n > 1)
        tui_win_invalidate(v->win, 0, HEAD, 0, 0);
    else
        tui_win_scroll(v->win, HEAD, HEAD + v->rows, 1);
}

static void scroll_up(View *v, int n)
{
    u32 top = v->at[0], at = top;
    int k;

    for (k = 0; k < n && at > 0; k++)
        at = prev_line(v, at);
    if (k == 0)
        return;
    if (k == 1 && next_line(v, at) == top) {
        memmove(v->at + 1, v->at, v->rows * sizeof v->at[0]);
        v->at[0] = at;
        layout_from(v, v->rows);        /* only the scroll bar */
        tui_win_scroll(v->win, HEAD, HEAD + v->rows, -1);
    } else {                    /* or a very long line is cut elsewhere */
        show(v, at);
    }
}

/* ================= painting ================= */

/* "00000010  48 65 6C 6C 6F ...  Hello..." Returns the length. */
static int hex_row(View *v, u32 off, u8 *out)
{
    static const char digits[] = "0123456789ABCDEF";
    u8 b[HEX];
    u16 n = fetch(v, off, b, HEX), i;
    char num[12];

    memset(out, ' ', 76);
    gus_fmt(num, sizeof num, "%08lX", (unsigned long)off);
    memcpy(out, num, 8);
    for (i = 0; i < n; i++) {
        out[10 + 3 * i + (i >= 8)] = (u8)digits[b[i] >> 4];
        out[11 + 3 * i + (i >= 8)] = (u8)digits[b[i] & 15];
        out[60 + i] = (u8)(b[i] < 32 || b[i] > 126 ? '.' : b[i]);
    }
    return 60 + n;
}

/* The part of a line from column v->left on. Returns its length. */
static int text_row(View *v, u32 off, u32 end, u8 *out, int width)
{
    int x = 0, to, skip = v->wrap ? 0 : v->left, len = 0;
    u16 n, i, k;
    u8 c;

    while (off < end && x < skip + width) {
        n = fetch(v, off, v->chunk, (u16)GUS_MIN(end - off, CHUNK));
        if (n == 0)
            break;
        for (i = 0; i < n && x < skip + width; i = (u16)(i + k)) {
            k = get_char(v, v->chunk + i, (u16)(n - i), i > 0 && off + n < end,
                         &c);
            if (k == 0)
                break;
            if (c >= ' ' && c != 127) {     /* most are */
                if (x++ >= skip)
                    out[len++] = c;
                continue;
            }
            if (c == '\n')
                return len;
            to = advance(x, c);
            c = (u8)(c == '\t' ? ' ' : '.');
            for (; x < to; x++)
                if (x >= skip && len < width)
                    out[len++] = c;
        }
        off += i;
    }
    return len;
}

static void view_paint(TuiWin *w)
{
    View *v = (View *)tui_win_data(w);
    u8 out[256];
    int y, y1, i, n, width = GUS_MIN(tui_win_width(w), 255);
    ScrAttr a = tui_attr(TR_TEXT);

    for (tw_dirty_rows(w, &y, &y1); y < y1; y++) {
        if (y < HEAD) {
            dk_cell(w, 0, y, width, v->info, tui_attr(TR_TEXT_DIM),
                    tui_attr(TR_TEXT_DIM));
            continue;
        }
        i = y - HEAD;
        n = 0;
        if (i < (int)v->rows && v->at[i] < v->size)
            n = v->hex ? hex_row(v, v->at[i], out)
                       : text_row(v, v->at[i], v->at[i + 1], out, width);
        tw_putn(w, 0, y, out, n, a);
        tw_fill(w, n, y, width - n, 1, ' ', a);
    }
}

/* ================= commands and events ================= */

static void set_mode(View *v, int hex, int wrap)
{
    u32 top = v->at[0];

    v->hex = (u8)hex;
    v->wrap = (u8)wrap;
    v->left = 0;
    if (hex)
        top = top / HEX * HEX;
    else if (top > 0)
        top = prev_line(v, GUS_MIN(top + 1, v->size));
    show(v, top);
}

static int view_command(TuiWin *w, u16 cmd, const TuiArg *arg)
{
    View *v = (View *)tui_win_data(w);
    int page = GUS_MAX((int)v->rows - 1, 1);

    (void)arg;
    switch (cmd) {
    case CMD_EDIT_UP:
        scroll_up(v, 1);
        break;
    case CMD_EDIT_DOWN:
        scroll_down(v, 1);
        break;
    case CMD_EDIT_PAGEUP:
        scroll_up(v, page);
        break;
    case CMD_EDIT_PAGEDOWN:
        scroll_down(v, page);
        break;
    case CMD_EDIT_TOP:
        show(v, 0);
        break;
    case CMD_EDIT_BOTTOM:
        go_end(v);
        break;
    case CMD_EDIT_LEFT:
    case CMD_EDIT_RIGHT:
        if (v->wrap || v->hex)
            break;
        if (cmd == CMD_EDIT_RIGHT)
            v->left = (u16)GUS_MIN(v->left + 8, (int)LINE_BYTES);
        else
            v->left = (u16)(v->left > 8 ? v->left - 8 : 0);
        tui_win_invalidate(w, 0, HEAD, 0, 0);
        break;
    case CMD_VIEW_WRAP:
        set_mode(v, 0, !v->wrap);
        break;
    case CMD_VIEW_HEX:
        set_mode(v, !v->hex, v->wrap);
        break;
    default:
        return GE_UNSUPPORTED;
    }
    return GE_OK;
}

static u8 view_state(TuiWin *w, u16 cmd)
{
    const View *v = (const View *)tui_win_data(w);

    switch (cmd) {
    case CMD_VIEW_WRAP:
        return (u8)(TUI_CS_ENABLED | (v->wrap && !v->hex ? TUI_CS_CHECKED :
                                      0));
    case CMD_VIEW_HEX:
        return (u8)(TUI_CS_ENABLED | (v->hex ? TUI_CS_CHECKED : 0));
    case CMD_EDIT_TOP:
    case CMD_EDIT_BOTTOM:
        return TUI_CS_ENABLED;
    }
    return TUI_CS_UNKNOWN;
}

/* Linear mode: the rows that have come into view. */
static void view_line(View *v, u16 what)
{
    const u8 how = (u8)(1 + v->wrap + 2 * v->hex);
    int i;

    if (what != TUI_LN_HERE)
        return;
    if (v->told != how)
        v->told_from = v->told_to = 0;
    for (i = 0; i < (int)v->rows; i++)
        if (v->at[i] < v->told_from || v->at[i] >= v->told_to)
            tui_say_rows(v->win, HEAD + i, HEAD + i + 1);
    v->told = how;
    v->told_from = v->at[0];
    v->told_to = v->at[v->rows];
    tui_said();
}

static int view_event(TuiWin *w, const TuiEvent *ev)
{
    static const u16 hints[] = {
        CMD_VIEW_WRAP, CMD_VIEW_HEX, CMD_WINDOW_CLOSE, 0
    };
    View *v = (View *)tui_win_data(w);

    switch (ev->type) {
    case TUI_EV_FOCUS:
        dk_hint(STR_VIEW_HINT, KC_VIEW, hints);
        break;
    case TUI_EV_BLUR:
        tui_status_hint("");
        break;
    case TUI_EV_RESIZE:
        if (v->win != NULL)
            show(v, v->at[0]);
        break;
    case TUI_EV_MOUSE:
        if (ev->mouse == SM_WHEEL_UP)
            scroll_up(v, 3);
        else if (ev->mouse == SM_WHEEL_DOWN)
            scroll_down(v, GUS_MIN(3, (int)v->rows));
        return 1;
    case TUI_EV_KEY:
        if (ev->key == SK_ESC)
            tui_cmd_post(CMD_WINDOW_CLOSE, 0);
        return ev->key == SK_ESC;
    case TUI_EV_LINE:
        view_line(v, ev->key);
    }
    return 0;
}

static void view_free(View *v)
{
    if (v->copy)
        os_remove(v->path);
    mem_free(v->pages);
    mem_pfree(v);
}

static void view_destroy(TuiWin *w)
{
    View *v = (View *)tui_win_data(w);

    view_free(v);
}

static const TuiWinClass view_class = {
    "view", KC_VIEW, MENU_VIEW, view_paint, view_event, view_command,
    view_state, NULL, view_destroy, NULL
};

/* ================= what kind of file ================= */

/* Bytes that do not occur in texts: NUL, or many other control codes. */
static int is_binary(const u8 *b, u16 n)
{
    u16 i, odd = 0;

    for (i = 0; i < n; i++) {
        if (b[i] == 0)
            return 1;
        if (b[i] < 32 && strchr("\b\t\n\f\r\033", b[i]) == NULL)
            odd++;
    }
    return odd > n / 16;
}

static void describe_as(char *buf, u16 size, int binary, const OsStat *st)
{
    char date[11];
    GusDate d;

    gus_date_from_time(st->mtime + (u32)os_tz_offset(st->mtime), &d);
    gus_fmt_date(date, &d);
    gus_fmt(buf, size, tui_str((u16)(binary ? STR_VIEW_BINARY :
                                     STR_VIEW_TEXT)),
            (unsigned long)st->size, date);
}

static int view_describe(const char *path, char *buf, u16 size)
{
    u8 b[256];
    OsStat st;
    OsFile f;
    i16 n;
    int r = os_stat(path, &st);

    if (r != GE_OK)
        return r;
    f = os_open(path, OS_RD);
    if (f < 0)
        return f;
    n = os_read(f, b, sizeof b);
    os_close(f);
    if (n < 0)
        return n;
    describe_as(buf, size, is_binary(b, (u16)n), &st);
    return GE_OK;
}

/* ================= opening ================= */

/* Fills v; the first page is read. */
static int load(View *v, const char *path)
{
    char abs[GUS_PATH_MAX];
    const GusModule *m;
    OsStat st;
    OsFile f;
    u16 n;
    int r, k;

    r = os_path_abs(abs, sizeof abs, path);
    if (r == GE_OK) {
        v->copy = doc_as_saved(abs, v->path, sizeof v->path) == 1;
        if (!v->copy)
            gus_strlcpy(v->path, abs, sizeof v->path);
        r = os_stat(v->path, &st);
    }
    if (r != GE_OK)
        return r;
    if (st.is_dir)
        return GE_UNSUPPORTED;
    f = os_open(v->path, OS_RD);
    if (f < 0)
        return f;
    v->pages = mem_alloc(PAGE * PAGES);
    if (v->pages == 0) {
        os_close(f);
        return GE_NOMEM;
    }
    for (k = 0; k < PAGES; k++)
        v->page[k] = NO_PAGE;
    v->size = st.size;
    read_page(v, 0, 0, f);
    n = fetch(v, 0, v->chunk, CHUNK);
    v->hex = (u8)is_binary(v->chunk, n);
    v->other = (u8)(strncmp((const char *)v->chunk, "%gus ", 5) == 0
                    ? 0 : io_system_set());
    v->wrap = 1;
    describe_as(v->info, sizeof v->info, v->hex, &st);
    m = app_module_for(abs);
    if (m != NULL && m != &view_module && m->describe != NULL &&
        app_module_use(m) == GE_OK)
        m->describe(v->path, v->info, sizeof v->info);
    return GE_OK;
}

int desk_view(const char *path)
{
    char buf[100];
    View *v = (View *)mem_pcalloc(sizeof *v);
    int r = v != NULL ? load(v, path) : GE_NOMEM;

    if (r == GE_OK) {
        gus_fmt(buf, sizeof buf, tui_str(STR_VIEW_TITLE),
                os_path_base(path));
        v->win = tui_win_open(&view_class, buf, 0, 0, 0, 0, TW_DOC, v);
        if (v->win != NULL) {
            tui_win_cursor(v->win, 0, HEAD, !scr_caps()->hide_cursor);
            show(v, 0);
            return GE_OK;
        }
        r = GE_NOMEM;
    }
    if (v != NULL)
        view_free(v);
    gus_fmt(buf, sizeof buf, tui_str(STR_CANNOT_OPEN), os_path_base(path));
    tui_error(buf, r);
    return r;
}

/* The module opens nothing new: without a file it asks for one. */
static int view_open(const char *path)
{
    return path != NULL ? desk_view(path) : tui_cmd(CMD_FILE_OPEN, NULL);
}

const GusModule view_module = {
    "view", "View", "*", NULL, view_open, NULL, view_describe
};
