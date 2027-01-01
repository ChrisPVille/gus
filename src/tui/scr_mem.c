/* scr_mem.c -- the memory driver: a 16-colour screen for tests. */
#include "gus.h"
#include "gusscr.h"
#include "gusmem.h"
#include "scr_int.h"
#include <string.h>

#define QUEUE 128               /* a power of two */

static int cols = 80, rows = 25;
static ScrCell *cells;
static int cur_x, cur_y, cur_shape;
static u32 puts_count;
static ScrEvent *queue;
static u16 qhead, qtail;        /* free running */

void scr_mem_size(int c, int r)
{
    cols = c;
    rows = r;
}

static ScrCell *at(int x, int y)
{
    return cells + ((u16)y * (u16)cols + (u16)x);
}

static void blank(int y, int n, ScrAttr a)
{
    ScrCell *c = at(0, y);
    u16 k;

    for (k = (u16)(n * cols); k > 0; k--, c++) {
        c->ch = ' ';
        c->mono = SCR_ATTR_MONO(a);
        c->color = SCR_ATTR_COLOR(a);
    }
}

static int get_cells(int w, int h)
{
    u32 size = (u32)w * (u32)h * sizeof(ScrCell);
    ScrCell *p;

    if (w < 1 || w > 255 || h < 1 || h > 255 || size > MEM_BLOCK_MAX)
        return GE_RANGE;
    p = (ScrCell *)mem_palloc((u16)size);
    if (p == NULL)
        return GE_NOMEM;
    mem_pfree(cells);
    cells = p;
    cols = w;
    rows = h;
    blank(0, rows, SCR_ATTR_DEF);
    return GE_OK;
}

static int m_open(ScrCaps *caps)
{
    int r = get_cells(cols, rows);

    if (r != GE_OK)
        return r;
    puts_count = 0;
    caps->cols = (u8)cols;
    caps->rows = (u8)rows;
    caps->tier = 2;
    caps->colors = 16;
    caps->line_draw = 1;
    caps->scroll_region = 1;
    caps->hide_cursor = 1;
    caps->mouse = 1;
    caps->pc_keys = 1;
    caps->keys = SCR_K_LONG;
    return GE_OK;
}

static void m_close(void)
{
    mem_pfree(cells);
    mem_pfree(queue);
    cells = NULL;
    queue = NULL;
    qhead = qtail = 0;
}

static void m_put(int x, int y, const ScrCell *c, int n)
{
    memcpy(at(x, y), c, n * sizeof *c);
    puts_count++;
}

static void m_scroll(int top, int bot, int n, ScrAttr fill)
{
    int k = n < 0 ? -n : n;
    u16 size = (u16)((u16)((bot - top + 1 - k) * cols) * sizeof(ScrCell));

    if (n > 0)
        memmove(at(0, top), at(0, top + k), size);
    else
        memmove(at(0, top + k), at(0, top), size);
    blank(n > 0 ? bot + 1 - k : top, k, fill);
}

static void m_clear(ScrAttr fill)
{
    blank(0, rows, fill);
}

static void m_cursor(int x, int y, int shape)
{
    cur_x = x;
    cur_y = y;
    cur_shape = shape;
}

static void m_nothing(void)
{
}

/* Never waits. Waiting for ever on an empty queue would hang the test, so
 * that reports the end of the terminal. */
static int m_read(ScrEvent *ev, u16 timeout_ms)
{
    if (qhead == qtail)
        return timeout_ms == 0xFFFF ? GE_EOF : 0;
    *ev = queue[qtail++ & (QUEUE - 1)];
    scr_more = qhead != qtail;
    if (ev->type == SCR_EV_RESIZE && get_cells(ev->x, ev->y) != GE_OK) {
        ev->x = (i16)cols;
        ev->y = (i16)rows;
    }
    return 1;
}

const ScrCell *scr_mem_cell(int x, int y)
{
    return at(x, y);
}

void scr_mem_cursor(int *x, int *y, int *shape)
{
    *x = cur_x;
    *y = cur_y;
    *shape = cur_shape;
}

void scr_mem_feed(const ScrEvent *ev)
{
    if (queue == NULL)
        queue = (ScrEvent *)mem_palloc((u16)(QUEUE * sizeof(ScrEvent)));
    if (queue != NULL && (u16)(qhead - qtail) < QUEUE)
        queue[qhead++ & (QUEUE - 1)] = *ev;
    scr_more = 1;
}

u32 scr_mem_puts(void)
{
    return puts_count;
}

const ScrDriver scr_drv_mem = {
    "mem", m_open, m_close, m_put, m_scroll, m_clear, m_cursor, m_nothing,
    m_nothing, m_read
};
