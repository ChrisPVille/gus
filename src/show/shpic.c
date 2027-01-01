/* shpic.c -- the chart of a slide as a picture (OWN-17): the one where the cursor
 * is in the outline, otherwise the first one. */
#include "sh_int.h"
#include "gusprint.h"
#include "gusres.h"
#include <string.h>

typedef struct Pic {
    const ShObjType *type;
    ShObject ob;
    char text[SH_OBJ_TEXT];
} Pic;

static int draw(void *ctx, PrOut *o, PrLen x, PrLen y, PrLen w, PrLen h)
{
    const Pic *p = (const Pic *)ctx;

    return p->type->print(&p->ob, o, x, y, w, h);
}

/* 1 if the paragraph is a chart, which is then in p. */
static int is_chart(ShWin *w, const ShPara *q, Pic *p)
{
    if (q->kind != SK_OBJECT)
        return 0;
    p->type = sh_object(w->w.d->tx, q, p->text, SH_OBJ_TEXT, &p->ob);
    return p->type != NULL && strcmp(p->type->name, "chart") == 0 &&
        p->type->print != NULL;
}

static int find(ShWin *w, Pic *p)
{
    const u32 at = ed_pos(w->w.v);
    ShSlide s;
    ShPara q;
    u32 pos;

    sh_slide(sh_deck(w), sh_current(w), &s);
    if (w->view == SV_OUTLINE)
        for (pos = s.from; sh_para(sh_deck(w), &pos, s.to, &q); )
            if (q.from <= at && at <= q.end && is_chart(w, &q, p))
                return 1;
    for (pos = s.from; sh_para(sh_deck(w), &pos, s.to, &q); )
        if (is_chart(w, &q, p))
            return 1;
    return 0;
}

static int save(Pic *pic, const char *path, const char *type, int size)
{
    PrDrawing p;
    int rc;

    memset(&p, 0, sizeof p);
    p.type = type;
    p.size = size;
    p.title = os_path_base(path);
    p.draw = draw;
    p.ctx = pic;
    p.progress = tui_progress_update;
    tui_progress_begin(tui_str(STR_SH_PIC), os_path_base(path));
    rc = pr_pic_save(&p, path);
    tui_progress_end();
    if (rc == GE_OK)
        app_notifyf(tui_str(STR_X_WRITTEN), os_path_base(path));
    else if (rc != GE_CANCEL)
        wr_error(STR_WR_CANNOT_EXPORT, os_path_base(path), rc);
    return rc;
}

/* path: NULL asks; from a macro the extension decides. */
int sh_picture(ShWin *w, const char *path)
{
    static u8 last, size = 1;
    char buf[GUS_PATH_MAX];
    TuiExport x;
    Pic *pic = (Pic *)mem_palloc(sizeof *pic);
    int rc = GE_OK;

    if (pic == NULL)
        return GE_NOMEM;
    pic->ob.deck = doc_path(w->w.d->doc);
    if (!find(w, pic)) {
        tui_msgbox(tui_str(STR_SH_PIC), tui_str(STR_SH_PIC_NONE), TUI_MB_OK);
        mem_pfree(pic);
        return GE_NOTFOUND;
    }
    memset(&x, 0, sizeof x);
    if (path != NULL) {
        rc = os_path_abs(buf, sizeof buf, path);
        if (rc == GE_OK)
            rc = save(pic, buf, os_path_ext(buf), size);
    } else {
        x.title = STR_SH_PIC;
        x.types = STR_SH_PIC_TYPES;
        x.opts = TUI_XO_DOTS;
        x.dots = size;
        x.type = last;
        rc = os_path_join(buf, sizeof buf, app_setting("home.dir", "."),
                          tui_str(STR_SH_PIC_NAME));
        if (rc == GE_OK && tui_export_dialog(&x, buf, sizeof buf) != IDOK)
            rc = GE_CANCEL;
        if (rc == GE_OK) {
            last = (u8)x.type;
            size = x.dots;
            rc = save(pic, buf, x.ext, size);
        }
    }
    mem_pfree(pic);
    return rc;
}
