/* tui_res.c -- access to the compiled resources (see tui_int.h). */
#include "gus.h"
#include "guscore.h"
#include "tui_int.h"
#include "gusres.h"
#include <string.h>

const char *tui_res_text(u16 ref)
{
    static const u8 *const pools[4] = {
        gr_text0, gr_text1, gr_text2, gr_text3
    };

    return (const char *)pools[ref >> 14] + ((ref & 0x3FFF) << 1);
}

const char *tui_str(u16 id)
{
    return id >= 1 && id <= GR_NSTRING ? tui_res_text(gr_strings[id - 1])
                                       : "";
}

/* ---- commands ---- */

/* Text n of a command: 0 name, 1 title, 2 help. */
static const char *cmd_text(u16 cmd, int n)
{
    if (cmd < 1 || cmd > GR_NCMD)
        return "";
    return tui_res_text(gr_cmds[3 * (cmd - 1) + n]);
}

const char *tui_cmd_name(u16 cmd)
{
    return cmd_text(cmd, 0);
}

const char *tui_cmd_title(u16 cmd)
{
    return cmd_text(cmd, 1);
}

const char *tui_cmd_help(u16 cmd)
{
    return cmd_text(cmd, 2);
}

u16 tui_cmd_count(void)
{
    return GR_NCMD;
}

u16 tui_cmd_find(const char *name)
{
    u16 lo = 0, hi = GR_NCMD, mid;
    int d;

    while (lo < hi) {
        mid = (u16)((lo + hi) >> 1);
        d = strcmp(name, tui_cmd_name(gr_cmd_sorted[mid]));
        if (d == 0)
            return gr_cmd_sorted[mid];
        if (d < 0)
            hi = mid;
        else
            lo = (u16)(mid + 1);
    }
    return 0;
}

/* ---- menus ---- */

static const u16 *menu_data(u16 menu)
{
    if (menu < 1 || menu > GR_NMENU)
        return NULL;
    return gr_menu_data + gr_menus[menu - 1];
}

int tui_res_menu_count(u16 menu)
{
    const u16 *m = menu_data(menu);

    return m != NULL ? m[0] : 0;
}

u16 tui_res_menu_popup(u16 menu, int i, const char **label)
{
    const u16 *m = menu_data(menu) + 1 + 2 * i;

    *label = tui_res_text(m[0]);
    return m[1];
}

int tui_res_popup_count(u16 popup)
{
    return gr_menu_data[popup];
}

void tui_res_popup_item(u16 popup, int i, ResItem *it)
{
    const u16 *p = gr_menu_data + popup + 1 + 3 * i;

    it->label = tui_res_text(p[0]);
    it->cmd = p[1];
    it->is_sub = (u8)(p[0] != 0 && p[1] == 0);
    it->arg = (u16)(it->is_sub ? 0 : p[2]);
    it->sub = p[2];
}

/* ---- dialogs ---- */

int tui_res_dlg(u16 dlg, ResDlg *d)
{
    const u16 *p;

    if (dlg < 1 || dlg > GR_NDLG)
        return 0;
    p = gr_dlg_data + gr_dlgs[dlg - 1];
    d->title = tui_res_text(p[0]);
    d->w = (u8)(p[1] >> 8);
    d->h = (u8)p[1];
    d->count = p[2];
    d->ctl = p + 3;
    return 1;
}

void tui_res_ctl(const ResDlg *d, u16 i, ResCtl *c)
{
    const u16 *p = d->ctl + 6 * i;

    c->kind = (u8)(p[0] >> 8);
    c->flags = (u8)p[0];
    c->id = p[1];
    c->x = (u8)(p[2] >> 8);
    c->y = (u8)p[2];
    c->w = (u8)(p[3] >> 8);
    c->h = (u8)p[3];
    c->max = p[4];
    c->label = tui_res_text(p[5]);
}

/* ---- labels ---- */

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
