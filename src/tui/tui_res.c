/* tui_res.c -- access to the compiled resources (see tui_int.h, tui_grc.h).
 *
 * On DOS they are not in memory (tui_grc.h). Texts are copied into a ring of
 * the last ones used; a menu and a dialog have a block of their own. The build
 * host does the same, so that its tests find a text used for too long.
 */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "tui_int.h"
#include "tui_grc.h"
#include <string.h>

#if defined GUS_DOS || defined GUS_HOST
#define COPIES 1
#endif

/* ================= items ================= */

static u32 dropped;             /* bit i: gr_files[i] cannot be read */

/* An item by its kind and number; `part` of a command. *len is 0 if there is
 * none. See GrFile.get for the rest. */
static const u8 *item(int kind, u16 n, int part, u8 *to, u16 *len)
{
    static u8 last[GR_KINDS];   /* the file the one before was in */
    const GrFile GR_FAR *f = gr_files + last[kind];
    u16 at = (u16)part, lo, hi;
    int k;

    *len = 0;
    if (n < f->first[kind] || n >= f[1].first[kind]) {
        if (n < gr_files[0].first[kind] ||
            n >= gr_files[gr_nfile].first[kind])
            return NULL;
        lo = 0;
        for (hi = gr_nfile; hi - lo > 1; ) {
            k = (lo + hi) >> 1;
            if (n < gr_files[k].first[kind])
                hi = (u16)k;
            else
                lo = (u16)k;
        }
        if (dropped >> lo & 1)
            return NULL;
        last[kind] = (u8)lo;
        f = gr_files + lo;
    }
    n = (u16)(n - f->first[kind]);
    if (kind == GR_STRING || kind == GR_CONTEXT) {
        if (kind == GR_CONTEXT)
            n = (u16)(n + f[1].first[GR_STRING] - f->first[GR_STRING]);
        return f->get[0](n, to, len);
    }
    for (k = GR_CMD; k < kind; k++)
        at = (u16)(at + (f[1].first[k] - f->first[k]) *
                        (k == GR_CMD ? GR_CMD_PARTS : 1));
    at = (u16)(at + (kind == GR_CMD ? n * GR_CMD_PARTS : n));
    return f->get[1](at, to, len);
}

#ifdef GUS_DOS
void tui_res_drop(const char *name)
{
    u16 i, k = 0;

    while (*name)
        k = (u16)(k * 31 + (u8)*name++);
    for (i = 0; i < gr_nfile; i++)
        if (gr_files[i].name == k)
            dropped |= (u32)1 << i;
}
#endif

#ifdef COPIES

#define RING 2048               /* what TEXT_MAX of grc.py needs, twice */
#define TEXTS 40

static char ring[RING];
static struct {
    u16 key;                    /* kind, part and number */
    u16 at, n;                  /* place and length in the ring */
} text_of[TEXTS];
static u8 texts;
static u16 ring_end;            /* where the next text goes */

/* Bytes from the beginning of text i to the end of the newest. */
static u16 age(u16 i)
{
    return (u16)(((ring_end - text_of[i].at - 1) & (RING - 1)) + 1);
}

/* 1 if text i need not go for n bytes at ring_end. */
static int stays(u16 i, u16 n)
{
#ifdef GUS_HOST
    /* As early as is allowed, and for all to see. */
    if (age(i) > RING / 2) {
        memset(ring + text_of[i].at, '#', text_of[i].n - 1);
        return 0;
    }
#endif
    return text_of[i].at >= ring_end + n ||
           text_of[i].at + text_of[i].n <= ring_end;
}

/* Makes room for n bytes: forgets the texts there, and one more if there are
 * too many. */
static char *ring_room(u16 n)
{
    u16 i, k = 0, old = 0;

    if (ring_end + n > RING)
        ring_end = 0;
    for (i = 0; i < texts; i++)
        if (stays(i, n))
            text_of[k++] = text_of[i];
    texts = (u8)k;
    if (texts == TEXTS) {
        for (i = 1; i < TEXTS; i++)
            if (age(i) > age(old))
                old = i;
        text_of[old] = text_of[--texts];
    }
    return ring + ring_end;
}

static const char *text(int kind, u16 n, int part)
{
    const u16 what = (u16)(kind == GR_CMD ? 1 + part : kind ? 5 : 0);
    const u16 key = (u16)(what << 12 | n);
    const char *was = NULL;
    const u8 *p;
    char *to;
    u16 i, len;

    for (i = 0; i < texts; i++)
        if (text_of[i].key == key) {
            was = ring + text_of[i].at;
            if (age(i) <= RING / 2)
                return was;
            break;
        }
    /* A text that is about to go gets a new place. */
    if (was != NULL)
        len = text_of[i].n;
    else
        (void)item(kind, n, part, NULL, &len);
    if (len == 0)
        return "";
    if (was != NULL)
        text_of[i] = text_of[--texts];
    to = ring_room(len);
    if (was != NULL) {
        memmove(to, was, len);
    } else {
        p = item(kind, n, part, (u8 *)to, &len);
        if (p != (u8 *)to)
            memcpy(to, p, len);
    }
    text_of[texts].key = key;
    text_of[texts].at = ring_end;
    text_of[texts++].n = len;
    ring_end = (u16)((ring_end + len) & (RING - 1));
    return to;
}

/* A menu or dialog in a block of its own, NULL if there is none. */
static u8 *load(int kind, u16 n)
{
    const u8 *from;
    u16 len;
    u8 *p;

    (void)item(kind, n, 0, NULL, &len);
    p = len > 0 ? (u8 *)mem_palloc(len) : NULL;
    from = p != NULL ? item(kind, n, 0, p, &len) : p;
    if (from != p)
        memcpy(p, from, len);
    return p;
}

/* The menus used last: that of the bar, and a context menu or that of the
 * window before. */
static struct {
    u16 menu;                   /* 0 = none */
    u8 *p;
} held[2];

static const u8 *menu_data(u16 menu)
{
    u8 *p;

    if (menu == 0)
        return NULL;
    if (held[0].menu != menu) {
        p = held[1].p;
        if (held[1].menu != menu) {
            mem_pfree(p);
            p = load(GR_MENU, menu);
        }
        held[1] = held[0];
        held[0].menu = (u16)(p != NULL ? menu : 0);
        held[0].p = p;
    }
    return held[0].p;
}

void tui_res_free(void)
{
    mem_pfree(held[0].p);
    mem_pfree(held[1].p);
    memset(held, 0, sizeof held);
}

#else

static const char *text(int kind, u16 n, int part)
{
    u16 len;
    const u8 *p = item(kind, n, part, NULL, &len);

    return p != NULL ? (const char *)p : "";
}

/* The menu asked for last: painting one asks for each of its lines. */
static const u8 *menu_data(u16 menu)
{
    static const u8 *p;
    static u16 last;
    u16 len;

    if (menu != last) {
        p = item(GR_MENU, menu, 0, NULL, &len);
        last = menu;
    }
    return p;
}

void tui_res_free(void)
{
}

#endif

/* Word i of a blob. */
#define WORD(p, i) gus_get16((p) + 2 * (i))

/* A text of a blob, which begins at p. */
static const char *blob_text(const u8 *p, u16 at)
{
    return at ? (const char *)p + at : "";
}

/* ================= texts ================= */

const char *tui_str(u16 id)
{
    return text(GR_STRING, id, 0);
}

const char *tui_res_context(u16 kc)
{
    return text(GR_CONTEXT, kc, 0);
}

const char *tui_cmd_name(u16 cmd)
{
    return text(GR_CMD, cmd, 0);
}

const char *tui_cmd_title(u16 cmd)
{
    return text(GR_CMD, cmd, 1);
}

const char *tui_cmd_help(u16 cmd)
{
    return text(GR_CMD, cmd, 2);
}

int tui_cmd_takes_arg(u16 cmd)
{
    return *text(GR_CMD, cmd, 3) == '1';
}

u16 tui_cmd_count(void)
{
    return (u16)(gr_files[gr_nfile].first[GR_CMD] - 1);
}

u16 tui_cmd_named(void)
{
    return gr_ncmd;
}

u16 tui_cmd_by_name(u16 i)
{
    return gr_cmd_sorted[i];
}

u16 tui_cmd_find(const char *name)
{
    const u16 n = tui_cmd_count();
    const char *s;
    u16 sum = 0, i;

    for (s = name; *s; s++)
        sum = (u16)(sum * 31U + (u8)*s);
    if (s != name)
        for (i = 0; i < n; i++)
            if (gr_cmd_sum[i] == sum &&
                strcmp(name, tui_cmd_name((u16)(i + 1))) == 0)
                return (u16)(i + 1);
    return 0;
}

/* ================= menus ================= */

int tui_res_menu_count(u16 menu)
{
    const u8 *m = menu_data(menu);

    return m != NULL ? WORD(m, 0) : 0;
}

u16 tui_res_menu_popup(u16 menu, int i, const char **label)
{
    const u8 *m = menu_data(menu);

    *label = "";
    if (m == NULL)
        return 0;
    *label = blob_text(m, WORD(m, 1 + 2 * i));
    return WORD(m, 2 + 2 * i);
}

int tui_res_popup_count(u16 menu, u16 popup)
{
    const u8 *m = menu_data(menu);

    return m != NULL ? WORD(m + popup, 0) : 0;
}

void tui_res_popup_item(u16 menu, u16 popup, int i, ResItem *it)
{
    const u8 *m = menu_data(menu), *p;
    u16 last;

    it->label = it->arg = "";
    it->cmd = it->sub = 0;
    it->is_sub = 0;
    if (m == NULL)
        return;
    p = m + popup + 2 + 6 * i;
    it->label = blob_text(m, WORD(p, 0));
    it->cmd = WORD(p, 1);
    last = WORD(p, 2);
    if (it->cmd) {
        it->arg = blob_text(m, last);
    } else if (*it->label) {
        it->is_sub = 1;
        it->sub = last;
    }
}

/* ================= dialogs ================= */

int tui_res_dlg(u16 dlg, ResDlg *d)
{
    const u8 *p;

    d->mem = NULL;
#ifdef COPIES
    p = d->mem = load(GR_DLG, dlg);
#else
    {
        u16 len;

        p = item(GR_DLG, dlg, 0, NULL, &len);
    }
#endif
    if (p == NULL)
        return 0;
    d->blob = p;
    d->title = blob_text(p, WORD(p, 0));
    d->w = p[2];
    d->h = p[3];
    d->count = WORD(p, 2);
    return 1;
}

void tui_res_ctl(const ResDlg *d, u16 i, ResCtl *c)
{
    const u8 *p = d->blob + 6 + 12 * i;

    c->kind = (u8)(p[0] & 15);
    c->page = (u8)(p[0] >> 4);
    c->flags = p[1];
    c->id = WORD(p, 1);
    c->x = p[4];
    c->y = p[5];
    c->w = p[6];
    c->h = p[7];
    c->max = WORD(p, 4);
    c->label = blob_text(d->blob, WORD(p, 5));
}

/* ================= labels ================= */

int tui_label_len(const char *s)
{
    int n = 0;

    for (; *s; s++, n++)
        if (*s == '&' && s[1])
            s++;
    return n;
}

int tui_label_hot(const char *s)
{
    for (; *s; s++)
        if (*s == '&' && s[1]) {
            if (*++s != '&')
                return gus_tolower((u8)*s);
        }
    return 0;
}

int tui_label_draw(TuiWin *w, int x, int y, const char *s, ScrAttr a,
                   ScrAttr hot)
{
    int n = 0, k;
    ScrAttr use;

    if (w != NULL) {
        x += w->client.x0;
        y += w->client.y0;
    }
    while (*s) {
        use = a;
        k = 1;
        if (*s == '&' && s[1]) {
            if (*++s != '&')
                use = hot;
        } else {
            while (s[k] && s[k] != '&')
                k++;
        }
        scr_putn(x + n, y, (const u8 *)s, k, use);
        s += k;
        n += k;
    }
    return n;
}
