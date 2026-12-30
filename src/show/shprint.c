/* shprint.c -- print jobs (SH-4): slides, handouts with 2, 4 or 6 to a page
 * and notes pages, run by Write's job service in small pieces; the dialogs.
 *
 * Slides are set by shpage.c. For a printer of fixed pitch the page is a
 * canvas of cells that shcell.c draws slides on, as on the screen; its rows
 * are then printed from the top to the bottom. */
#include "sh_int.h"
#include "gusres.h"
#include <string.h>

#define DESIGN_W PR_PT(740)     /* the width the sheets are made for */
#define RATIO 680               /* height of a slide in 1/1000 of it */
#define GAP PR_PT(22)
#define INSET 40                /* text to frame, 1/1000 of the width */
#define CELL_W 7200L
#define CELL_H 12000L

#define J_PAGE 0                /* begin a page */
#define J_SLIDE 1               /* begin a slide */
#define J_SET 2
#define J_ROWS 3                /* fixed pitch: rows of the page */
#define J_NOTES 4
#define J_END 5                 /* end the page */
#define J_DONE 6

typedef struct Job {
    ShDeck k;
    const GssSheet *sheet;
    PrPage page;
    PrOut out;
    u8 form, state;
    u8 noting;                  /* notes go on, on the next page */
    u8 cell;                    /* place on the page */
    u8 nx, ny;                  /* places */
    u16 slide, slides, pages;
    u16 row;                    /* of the canvas */
    u16 from, to;               /* pages wanted, to = 0: all */
    u16 lost, lost_at;          /* slides that lost text, and the first one */
    ShCanvas c;                 /* fixed pitch */
    ShDraw draw;
    ShPaper p;
    ShSlide s;
    PrLen x, y, w, h;           /* the frame of the slide */
    PrLen note_y;
    u32 note_at;
    char deck[GUS_PATH_MAX];
} Job;

static const struct {
    char name[10];
    u8 nx, ny;
} forms[SF_COUNT] = {
    { "slides", 1, 1 }, { "handout2", 1, 2 }, { "handout4", 2, 2 },
    { "handout6", 2, 3 }, { "notes", 1, 1 }
};

int sh_form(const char *name)
{
    int i;

    for (i = 0; i < SF_COUNT; i++)
        if (gus_stricmp(name, forms[i].name) == 0)
            return i;
    return -1;
}

/* ================= the page ================= */

/* Paper across for slides, upright for the others and for line printers. */
static void set_page(Job *j, const TxDoc *tx, u16 copies)
{
    PrPage *p = &j->page;
    const int across = j->form == SF_SLIDES && !j->out.drv->fixed_pitch;
    char today[12];
    PrLen v;

    wr_today(today);
    (void)gss_page_setup(tx, p, today);
    gss_page_fonts(p, j->sheet);
    p->copies = copies;
    if (across != (p->width > p->height)) {
        v = p->width;
        p->width = p->height;
        p->height = v;
    }
    p->landscape = (u8)across;
    if (tx_prop_get(tx, "footer") == NULL) {
        strcpy(p->footer[0], "&t");
        p->footer[1][0] = 0;
        strcpy(p->footer[2], "&p");
    }
    if (tx_prop_get(tx, "page") == NULL ||
        gus_strstr(tx_prop_get(tx, "page"), "=", 0) == NULL) {
        p->left = p->right = p->top = p->bottom = PR_MM(17);
        p->header_y = p->footer_y = PR_MM(9);
    }
}

/* Finds the frame of the slide in place j->cell. */
static void find_frame(Job *j)
{
    const PrPage *p = &j->page;
    const PrLen w = p->width - p->left - p->right;
    const PrLen h = p->height - p->top - p->bottom;
    const PrLen cw = (w - GAP * (j->nx - 1)) / j->nx;
    const PrLen ch = (h - GAP * (j->ny - 1)) / j->ny;
    PrLen room = j->form == SF_NOTES ? h * 45 / 100 : ch;

    j->x = p->left + (cw + GAP) * (j->cell % j->nx);
    j->y = p->top + (ch + GAP) * (j->cell / j->nx);
    j->w = cw;
    j->h = room;
    if (j->form == SF_SLIDES && !j->out.drv->fixed_pitch)
        return;
    room = cw / 1000 * RATIO;
    if (room <= j->h) {
        j->h = room;
    } else {
        j->w = j->h / RATIO * 1000;
        j->x += (cw - j->w) / 2;
    }
}

static int put_frame(Job *j)
{
    PrOut *o = &j->out;
    const PrLen x = j->x, y = j->y, x1 = x + j->w, y1 = y + j->h;
    int rc = o->drv->rule(o, x, y, x1, y, 700L);

    if (rc == GE_OK)
        rc = o->drv->rule(o, x, y1, x1, y1, 700L);
    if (rc == GE_OK)
        rc = o->drv->rule(o, x, y, x, y1, 700L);
    return rc != GE_OK ? rc : o->drv->rule(o, x1, y, x1, y1, 700L);
}

/* ---- fixed pitch ---- */

/* Draws the frame of the slide on the canvas and begins with the slide. */
static void draw_cells(Job *j)
{
    const int x = (int)(j->x / CELL_W), y = (int)(j->y / CELL_H);
    const int w = (int)(j->w / CELL_W), h = (int)(j->h / CELL_H);
    static u8 line[32];
    int i, n;

    memset(line, '-', sizeof line);
    for (i = x + 1; i < x + w - 1; i += n) {
        n = GUS_MIN(x + w - 1 - i, (int)sizeof line);
        sh_putn(&j->c, i, y, line, n, 0);
        sh_putn(&j->c, i, y + h - 1, line, n, 0);
    }
    for (i = x; i < x + w; i += w - 1) {
        sh_put(&j->c, i, y, '+', 0);
        sh_put(&j->c, i, y + h - 1, '+', 0);
    }
    for (i = y + 1; i < y + h - 1; i++) {
        sh_put(&j->c, x, i, '|', 0);
        sh_put(&j->c, x + w - 1, i, '|', 0);
    }
    sh_draw_begin(&j->draw, &j->c, x + 1, y + 1, w - 2, h - 2, &j->k, &j->s,
                  j->deck, SH_ALL);
}

/* What a printer has for a semigraphic character. */
static u8 plain(u8 ch, u8 look)
{
    static const char map[] = "-|+++++++++=|++++##^v<>*x*.";

    if (look & SHL_SOLID)
        return '#';
    if (ch >= 1 && ch < sizeof map)
        return (u8)map[ch - 1];
    return ch < 32 ? ' ' : ch;
}

/* Cells from `at` on that need no printing, up to `end`. */
static const u8 *skip_blanks(const u8 *at, const u8 *end, u16 size)
{
    while (at < end && *at == ' ' && !(at[size] & SHL_SOLID))
        at++;
    return at;
}

#define BLANKS 6                /* so many are passed over, not printed */

/* Prints the next row that is not empty; 0 if there is none. */
static int put_row(Job *j, int *rc)
{
    PrOut *o = &j->out;
    const u16 size = (u16)(j->c.rows * j->c.cols);
    u8 buf[64];
    const u8 *row, *at, *end;
    int n, bold, blanks;

    for (; j->row < j->c.rows; j->row++) {
        row = j->c.ch + (u16)(j->row * j->c.cols);
        end = row + j->c.cols;
        at = skip_blanks(row, end, size);
        if (at == end)
            continue;
        for (*rc = GE_OK; at < end && *rc == GE_OK; ) {
            bold = at[size] & SHL_BOLD;
            for (n = blanks = 0; n < (int)sizeof buf && at + n < end &&
                 (at[size + n] & SHL_BOLD) == bold && blanks < BLANKS; n++) {
                buf[n] = plain(at[n], at[size + n]);
                blanks = buf[n] == ' ' ? blanks + 1 : 0;
            }
            *rc = o->drv->text(o, (PrLen)(at - row) * CELL_W,
                               j->row * CELL_H + CELL_H / 2,
                               bold ? PR_COURIER + PR_F_BOLD : PR_COURIER,
                               CELL_H, buf, (u16)(n - blanks));
            at = skip_blanks(at + n, end, size);
        }
        j->row++;
        return 1;
    }
    return 0;
}

/* ================= notes ================= */

/* How notes are set: as the sheet says, or on the grid. */
static GssPrint note_style(const Job *j)
{
    GssPrint g = *gss_print(j->sheet, "note");

    if (j->out.drv->fixed_pitch) {
        g.font = PR_COURIER;
        g.size = g.leading = g.space_after = CELL_H;
    }
    return g;
}

/* Sets one line of the notes. GE_EOF: the page is full; GE_OK: that was the
 * last one; GE_BUSY: there may be more. */
static int put_note(Job *j)
{
    const PrPage *pg = &j->page;
    const GssPrint g = note_style(j);
    ShPara a;
    u32 pos = j->note_at;

    do
        if (!sh_para(&j->k, &pos, j->s.to, &a))
            return GE_OK;
    while (a.kind != SK_NOTE);
    if (j->note_y + g.leading > pg->height - pg->bottom)
        return GE_EOF;
    if (j->note_at < a.from)
        j->note_at = a.from;
    j->note_y += g.leading;
    pos = sh_paper_line(j->k.tx, &j->out, j->note_at, a.end, &g, g.size,
                        pg->left, j->note_y - g.leading / 5,
                        pg->width - pg->left - pg->right, g.align);
    j->note_at = pos;
    if (pos > a.end)
        j->note_y += g.space_after;
    return io_wr_err(j->out.w) != GE_OK ? io_wr_err(j->out.w) : GE_BUSY;
}

/* ================= the job ================= */

static void job_end(void *job)
{
    Job *j = (Job *)job;

    pr_out_free(&j->out);
    sh_canvas_free(&j->c);
    sh_deck_free(&j->k);
    mem_pfree(j);
}

static int job_begin(void **job, const TxDoc *tx, const GssSheet *sheet,
                     const char *path, const WrOutput *o, const PrDriver *drv,
                     IoWr *w)
{
    Job *j = (Job *)mem_pcalloc(sizeof *j);
    int rc;

    *job = NULL;
    if (j == NULL)
        return GE_NOMEM;
    sh_deck_init(&j->k, tx);
    j->sheet = sheet;
    gus_strlcpy(j->deck, path, sizeof j->deck);
    j->form = (u8)(o->form < SF_COUNT ? o->form : SF_SLIDES);
    j->nx = forms[j->form].nx;
    j->ny = forms[j->form].ny;
    j->out.drv = drv;
    j->out.page = &j->page;
    j->out.w = w;
    j->from = o->from;
    j->to = o->to;
    set_page(j, tx, o->copies);
    rc = GE_OK;
    if (drv->fixed_pitch)
        rc = sh_canvas_new(&j->c, (int)(j->page.width / CELL_W),
                           (int)(j->page.height / CELL_H));
    if (rc == GE_OK)
        rc = drv->begin_doc(&j->out);
    if (rc != GE_OK) {
        job_end(j);
        return rc;
    }
    j->slides = sh_count(&j->k);
    *job = j;
    return GE_OK;
}

static u16 job_pages(const void *job)
{
    return ((const Job *)job)->pages;
}

/* The number of all pages; notes may need more than one for a slide. */
static u16 all_pages(const Job *j)
{
    const u16 per = (u16)(j->nx * j->ny);

    return (u16)(j->form == SF_NOTES ? 0 : (j->slides + per - 1) / per);
}

static u16 page_no(const Job *j)
{
    return (u16)(j->pages + (u16)j->page.first_page);
}

static int begin_page(Job *j)
{
    PrOut *o = &j->out;
    int rc = o->drv->begin_page(o, page_no(j));

    if (rc == GE_OK)
        rc = pr_draw_parts(o, 0, page_no(j), all_pages(j));
    if (o->drv->fixed_pitch)
        sh_canvas_clear(&j->c);
    j->row = 0;
    j->cell = 0;
    j->note_y = j->page.top;
    return rc;
}

static int end_page(Job *j)
{
    PrOut *o = &j->out;
    int rc = pr_draw_parts(o, 1, page_no(j), all_pages(j));

    if (rc == GE_OK)
        rc = o->drv->end_page(o);
    j->pages++;
    return rc;
}

static int begin_slide(Job *j)
{
    const int frame = j->form != SF_SLIDES;
    PrLen in;

    sh_slide(&j->k, j->slide, &j->s);
    find_frame(j);
    if (j->out.drv->fixed_pitch) {
        draw_cells(j);
        return GE_OK;
    }
    in = frame ? j->w / 1000 * INSET : 0;
    sh_paper_begin(&j->p, &j->k, j->sheet, j->deck, &j->out, &j->s, j->x + in,
                   j->y + in, j->w - 2 * in, j->h - 2 * in,
                   frame ? DESIGN_W + DESIGN_W / 1000 * 2 * INSET : DESIGN_W);
    return frame ? put_frame(j) : GE_OK;
}

/* The last job that was completed: slides that lost text. */
u16 sh_lost;
static u16 lost_at;

u16 sh_print_lost(u16 *first)
{
    const u16 n = sh_lost;

    *first = lost_at;
    sh_lost = 0;
    return n;
}

/* Notes a slide of which not all is on the page. */
static void note_lost(Job *j)
{
    if (!(j->out.drv->fixed_pitch ? j->draw.cut || j->draw.f.lost
                                  : j->p.lost) ||
        (j->to && (page_no(j) < j->from || page_no(j) > j->to)))
        return;
    if (j->lost++ == 0)
        j->lost_at = (u16)(j->slide + 1);
}

/* A slide is set: what comes next. */
static u8 after_slide(Job *j)
{
    note_lost(j);
    j->slide++;
    if (j->form == SF_NOTES) {
        j->note_at = j->s.from;
        j->note_y = j->y + j->h + GAP;
        return J_NOTES;
    }
    return (u8)(++j->cell < j->nx * j->ny && j->slide < j->slides ? J_SLIDE
                                                                  : J_END);
}

static int one_step(Job *j)
{
    int rc = GE_OK;

    switch (j->state) {
    case J_PAGE:
        rc = begin_page(j);
        /* Notes that need another page go on before the next slide. */
        j->state = (u8)(j->noting ? J_NOTES : J_SLIDE);
        break;
    case J_SLIDE:
        rc = begin_slide(j);
        j->state = J_SET;
        break;
    case J_SET:
        if (!j->out.drv->fixed_pitch)
            rc = sh_paper_step(&j->p);
        else if (sh_draw_step(&j->draw))
            rc = GE_BUSY;
        if (rc == GE_BUSY)
            return rc;
        j->state = after_slide(j);
        if (j->out.drv->fixed_pitch && j->state != J_SLIDE)
            j->state = J_ROWS;
        break;
    case J_ROWS:
        if (!put_row(j, &rc))
            j->state = (u8)(j->form == SF_NOTES ? J_NOTES : J_END);
        break;
    case J_NOTES:
        rc = put_note(j);
        if (rc == GE_BUSY)
            return rc;
        j->noting = rc == GE_EOF;
        if (rc == GE_EOF)
            rc = GE_OK;
        j->state = J_END;
        break;
    case J_END:
        rc = end_page(j);
        j->state = J_PAGE;
        if (j->slide >= j->slides && !j->noting) {
            if (rc == GE_OK)
                rc = j->out.drv->end_doc(&j->out, j->pages);
            j->state = J_DONE;
            sh_lost = j->lost;
            lost_at = j->lost_at;
        }
        break;
    default:
        return GE_OK;
    }
    return rc != GE_OK ? rc : j->state == J_DONE ? GE_OK : GE_BUSY;
}

/* A step here sets a line, or prepares something: as many as the lines asked
 * for, but one if there is no hurry. */
static int job_step(void *job, u16 units)
{
    int rc = GE_BUSY;

    if (units <= 2)
        units = 1;
    while (units-- > 0 && rc == GE_BUSY)
        rc = one_step((Job *)job);
    return rc;
}

const WrPrinter sh_printer = { job_begin, job_step, job_pages, job_end };

/* ================= the print dialog ================= */

/* Line number `row` of a string resource. */
void sh_row(u16 id, u16 row, char *buf, u16 size)
{
    const char *s = tui_str(id);
    u16 n = 0;

    for (; row > 0 && *s; s++)
        if (*s == '\n')
            row--;
    for (; s[n] && s[n] != '\n' && n < size - 1; n++)
        buf[n] = s[n];
    buf[n] = 0;
}

static void form_row(void *ctx, u16 row, char *buf, u16 size)
{
    (void)ctx;
    sh_row(STR_SH_FORMS, row, buf, size);
}

/* The form chosen last, for the next time. */
static u16 last_form;

static int print_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    WrOutput *o = (WrOutput *)ctx;
    i32 from = 0, to = 0, copies;

    if (msg == TUI_DM_CHANGE && (id == ID_SH_FROM || id == ID_SH_TO))
        tui_dlg_set_radio(d, ID_SH_SOME);
    if (msg != TUI_DM_BUTTON || id != IDOK)
        return 0;
    if (!tui_dlg_get_num(d, ID_SH_COPIES, &copies) || copies < 1) {
        tui_msgbox(tui_str(STR_WR_PRINT_TITLE), tui_str(STR_WR_BAD_COPIES),
                   TUI_MB_OK);
        tui_dlg_focus(d, ID_SH_COPIES);
        return 1;
    }
    if (tui_dlg_get_radio(d, ID_SH_ALL) == ID_SH_SOME &&
        (!tui_dlg_get_num(d, ID_SH_FROM, &from) || from < 1 ||
         !tui_dlg_get_num(d, ID_SH_TO, &to) || to < from || to > 32767)) {
        tui_msgbox(tui_str(STR_WR_PRINT_TITLE), tui_str(STR_SH_BAD_RANGE),
                   TUI_MB_OK);
        tui_dlg_focus(d, ID_SH_FROM);
        return 1;
    }
    o->from = (u16)from;
    o->to = (u16)to;
    o->copies = (u16)copies;
    return 0;
}

void sh_print_dialog(ShWin *w)
{
    char printer[61];
    WrOutput o;
    TuiDlg *d;
    const char *topic;
    int id;

    memset(&o, 0, sizeof o);
    d = tui_dlg_create(DLG_SH_PRINT, print_proc, &o);
    if (d == NULL) {
        tui_error(tui_str(STR_WR_CANNOT_ASK), GE_NOMEM);
        return;
    }
    tui_dlg_set_text(d, ID_SH_PRINTER, app_setting("printer", ""));
    tui_dlg_list(d, ID_SH_FORM, SF_COUNT, form_row, NULL);
    tui_dlg_set_sel(d, ID_SH_FORM, last_form);
    id = wr_print_format();
    tui_dlg_set_radio(d, id == WF_TEXT ? ID_SH_AS_TEXT
                         : id == WF_PCL ? ID_SH_AS_PCL
                         : id == WF_FX ? ID_SH_AS_FX
                         : id == WF_LQ ? ID_SH_AS_LQ : ID_SH_AS_PS);
    tui_dlg_set_radio(d, ID_SH_ALL);
    tui_dlg_set_num(d, ID_SH_COPIES, 1);
    topic = tui_help_context("show.print");
    id = tui_dlg_run(d);
    tui_help_context(topic);
    tui_dlg_get_text(d, ID_SH_PRINTER, printer, sizeof printer);
    o.printer = printer[0] ? printer : NULL;
    o.fmt = tui_dlg_get_radio(d, ID_SH_AS_PS);
    o.fmt = o.fmt == ID_SH_AS_TEXT ? WF_TEXT
            : o.fmt == ID_SH_AS_PCL ? WF_PCL
            : o.fmt == ID_SH_AS_FX ? WF_FX
            : o.fmt == ID_SH_AS_LQ ? WF_LQ : WF_PS;
    o.form = (u8)tui_dlg_get_sel(d, ID_SH_FORM);
    tui_dlg_free(d);
    if (id != IDOK)
        return;
    last_form = o.form;
    (void)wr_print_start(w->w.d, &o);
}

/* ================= export ================= */

static int export_to(ShWin *w, const char *path, int fmt, u16 form)
{
    WrOutput o;
    TxDoc *tx;
    int rc;

    if (fmt >= WF_PS) {
        memset(&o, 0, sizeof o);
        o.fmt = fmt;
        o.path = path;
        o.form = (u8)form;
        return wr_print_start(w->w.d, &o);
    }
    rc = sh_to_text(&tx, w->w.d->tx);
    if (rc == GE_OK) {
        rc = wr_write_file(tx, path, fmt, 72);
        tx_doc_free(tx);
    }
    if (rc != GE_OK)
        wr_error(STR_WR_CANNOT_EXPORT, os_path_base(path), rc);
    else
        app_notifyf(tui_str(STR_WR_SAVED), os_path_base(path));
    return rc;
}

int sh_export(ShWin *w, const char *path)
{
    /* In the order of the radio buttons, whose numbers follow each other. */
    static const u8 fmts[] = { WF_PDF, WF_PS, WF_PCL, WF_TEXT, WF_MD, WF_TXT };
    char buf[GUS_PATH_MAX];
    static u8 last;
    TuiDlg *d;
    const char *topic;
    int id, rc;

    if (path != NULL) {         /* from a macro: the extension decides */
        id = wr_format_of(path);
        rc = id == WF_GW ? GE_UNSUPPORTED
                         : os_path_abs(buf, sizeof buf, path);
        if (rc != GE_OK) {
            wr_error(STR_WR_CANNOT_EXPORT, os_path_base(path), rc);
            return rc;
        }
        return export_to(w, buf, id, last_form);
    }
    d = tui_dlg_create(DLG_SH_EXPORT, NULL, NULL);
    if (d == NULL) {
        tui_error(tui_str(STR_WR_CANNOT_ASK), GE_NOMEM);
        return GE_NOMEM;
    }
    tui_dlg_set_radio(d, ID_SH_X_PDF + last);
    tui_dlg_list(d, ID_SH_FORM, SF_COUNT, form_row, NULL);
    tui_dlg_set_sel(d, ID_SH_FORM, last_form);
    topic = tui_help_context("show.export");
    id = tui_dlg_run(d);
    if (id == IDOK) {
        last = (u8)(tui_dlg_get_radio(d, ID_SH_X_PDF) - ID_SH_X_PDF);
        last_form = tui_dlg_get_sel(d, ID_SH_FORM);
    }
    tui_dlg_free(d);
    if (id == IDOK) {
        wr_doc_path_for(w->w.d, buf, sizeof buf, wr_format_ext(fmts[last]));
        id = tui_file_dialog(tui_str(STR_SH_EXPORT), buf, sizeof buf,
                             wr_format_ext(fmts[last]), TUI_FD_SAVE);
    }
    tui_help_context(topic);
    return id == IDOK ? export_to(w, buf, fmts[last], last_form) : GE_CANCEL;
}
