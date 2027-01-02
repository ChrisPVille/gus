/* cachwin.c -- the window of a chart, and its dialog and commands.
 *
 * A chart is drawn in idle time, a few values in a slice, on a canvas that is
 * not shown; when it is ready, the rows that differ are painted. When cells
 * of it change it is drawn again, after the calculation. So typing in the
 * sheet never waits for a chart.
 *
 * The windows of a workbook's charts close with its last window. */
#include "ca_ui.h"
#include "ca_chart.h"
#include "gusres.h"

#define WORK 18                 /* of ch_step() in a slice */
#define SMALL 80                /* values: such a chart is drawn before its
                                 * window is painted for the first time */
#define ENOUGH 24               /* cells that differ: painted in a slice */

typedef struct CaChWin {
    struct CaChWin *next;
    TuiWin *win;
    CaDoc *d;
    u8 sheet;
    u16 no;
    u8 state;                   /* CS_* */
    u8 changed;                 /* its line in the file may be another */
    u8 row;                     /* CS_SHOWS: the next one to compare */
    int err;                    /* why there is no picture: GE_* */
    CaChart c;
    ChDraw draw;
    int cols, rows;
    u16 size;                   /* cells of a plane */
    u8 *cells;                  /* four planes: characters and looks as
                                 * shown, and as they are being drawn */
} CaChWin;

enum { CS_READY, CS_DUE, CS_DRAWS, CS_SHOWS };

static CaChWin *wins;
u8 ca_chart_windows;            /* how many: asked for each cell changed */

/* ================= drawing ================= */

static u8 *plane(const CaChWin *w, int i)
{
    return w->cells + (u16)i * w->size;
}

/* A canvas as large as the window. */
static void place(CaChWin *w)
{
    w->cols = GUS_MIN(tui_win_width(w->win), 200);
    w->rows = GUS_MIN(tui_win_height(w->win), 80);
    w->size = (u16)((u16)w->cols * (u16)w->rows);
    mem_pfree(w->cells);
    w->cells = w->cols > 0 && w->rows > 0
        ? mem_palloc((u16)(4 * w->size)) : NULL;
    if (w->cells != NULL) {
        memset(plane(w, 0), ' ', w->size);
        memset(plane(w, 1), 0, w->size);
    }
    w->state = CS_DUE;
    tui_win_invalidate(w->win, 0, 0, 0, 0);
}

static void begin(CaChWin *w)
{
    ChCanvas c;

    if (w->changed || w->c.b == NULL) {
        w->err = ca_chart_read(&w->c, w->d->b, w->sheet, w->no);
        if (w->err != GE_OK)
            w->c.b = NULL;              /* deleted; undo brings it back */
        w->changed = 0;
    } else {
        w->err = GE_OK;
        ca_chart_data(&w->c);
    }
    c.cols = w->cols;
    c.rows = w->rows;
    c.ch = plane(w, 2);
    c.look = plane(w, 3);
    w->state = CS_DRAWS;
    if (w->err == GE_OK) {
        ch_cells_begin(&w->draw, &w->c.d, &w->c.data, &c);
    } else {
        memset(c.ch, ' ', w->size);
        memset(c.look, 0, w->size);
    }
}

/* What is said in place of a chart. */
static u16 reason(const CaChWin *w)
{
    return (u16)(w->c.b == NULL ? STR_CA_CH_NONE
                 : w->err == GE_NOTFOUND ? STR_CA_CH_EMPTY
                 : w->err == GE_TOOBIG ? STR_CA_CH_SMALL : STR_CA_CH_RANGE);
}

/* The picture is complete. */
static void end(CaChWin *w)
{
    const u16 n = (u16)w->cols;
    u8 *ch2 = plane(w, 2);
    const char *s;
    int k;

    w->state = CS_SHOWS;
    w->row = 0;
    if (w->err != GE_OK) {
        s = tui_str(reason(w));
        k = GUS_MIN((int)strlen(s), w->cols);
        memcpy(ch2 + (u16)(w->rows / 2) * n + (w->cols - k) / 2, s, (u16)k);
    }
}

/* Some rows of it that are not on the screen yet: painting them is the work
 * of a slice. Returns 1 while there may be more. */
static int put_rows(CaChWin *w)
{
    const u16 n = (u16)w->cols;
    u8 *ch = plane(w, 0) + (u16)(w->row * n), *look = ch + w->size;
    const u8 *ch2 = look + w->size, *look2 = ch2 + w->size;
    u16 i, from, to, many = 0;

    for (; w->row < w->rows && many < ENOUGH; w->row++) {
        if (memcmp(ch, ch2, n) != 0 || memcmp(look, look2, n) != 0) {
            from = n;
            to = 0;
            for (i = 0; i < n; i++)
                if (ch[i] != ch2[i] || look[i] != look2[i]) {
                    ch[i] = ch2[i];
                    look[i] = look2[i];
                    from = GUS_MIN(from, i);
                    to = i;
                    many++;
                }
            tui_win_invalidate(w->win, from, w->row, to - from + 1, 1);
            many = (u16)(many + 4);
        }
        ch += n;
        look += n;
        ch2 += n;
        look2 += n;
    }
    if (w->row < w->rows)
        return 1;
    w->state = CS_READY;
    return 0;
}

/* A new window: a small chart is drawn at once, so that its place on the
 * screen is painted only once. */
static void draw_now(CaChWin *w)
{
    int rc;

    if (w->cells == NULL || ca_calc_pending(w->d->b))
        return;
    begin(w);
    if (w->err == GE_OK && (u32)w->c.data.points * w->c.data.series > SMALL)
        return;
    rc = w->err;
    if (rc == GE_OK)
        while ((rc = ch_step(&w->draw, WORK)) == 1)
            ;
    w->err = rc;
    end(w);
    memcpy(plane(w, 0), plane(w, 2), (u16)(2 * w->size));
    w->state = CS_READY;
}

static int idle(TuiWin *win)
{
    CaChWin *w = tui_win_data(win);
    int rc;

    if (w->state == CS_READY || w->cells == NULL)
        return 0;
    if (w->state == CS_DUE) {
        /* Calc's own idle work comes first; it will be back. */
        if (!w->d->b->manual && ca_calc_pending(w->d->b))
            return 0;
        begin(w);
        return 1;
    }
    if (w->state == CS_SHOWS)
        return put_rows(w);
    rc = w->err != GE_OK ? w->err : ch_step(&w->draw, WORK);
    if (rc == 1)
        return 1;
    w->err = rc;
    end(w);
    return 1;
}

void ca_chart_touched(const CaDoc *d, const FmRange *r, int layout)
{
    CaChWin *w;

    for (w = wins; w != NULL; w = w->next)
        if (w->d == d && (layout || w->c.b == NULL ||
                          ca_chart_uses(&w->c, r))) {
            w->state = CS_DUE;
            w->changed |= (u8)layout;
        }
}

/* ================= painting ================= */

/* Series differ by their characters; with colours by these, too. The first
 * colour is for a light background, the second for a dark one. */
static ScrAttr attr_of(u8 look)
{
    static const u8 colors[6] = { 11, 14, 10, 13, 12, 15 };
    ScrAttr a = tui_attr(TR_TEXT);
    u8 color = SCR_ATTR_COLOR(a);

    if (look == CH_L_TITLE)
        return tui_text_attr(TUI_TA_BOLD);
    if (look == CH_L_AXIS)
        return tui_attr(TR_TEXT_DIM);
    if (look < CH_L_SERIES || strcmp(tui_theme_name(), "mono") == 0 ||
        strcmp(tui_theme_name(), "plain") == 0)
        return a;
    color = colors[(look - CH_L_SERIES) % 6];    /* on black */
    return SCR_ATTR(color, SCR_ATTR_MONO(a));
}

/* Behind the last cell of row ch, look that looks like the one at x. */
static int run_end(const u8 *ch, const u8 *look, int x, int end, int block,
                   const ScrAttr *attr)
{
    const u8 *c = ch + x, *l = look + x, *const to = look + end;
    const int solid = *c == SG_BLOCK;
    u8 is;

    do {
        is = *l;
        if (!block)
            do
                l++;
            while (l < to && *l == is);
        else if (solid)
            do {
                l++;
                c++;
            } while (l < to && *l == is && *c == SG_BLOCK);
        else
            do {
                l++;
                c++;
            } while (l < to && *l == is && *c != SG_BLOCK);
    } while (l < to && *l != is &&
             attr[*l & CH_L_MASK] == attr[is & CH_L_MASK] &&
             (!block || (*c == SG_BLOCK) == solid));
    return (int)(l - look);
}

static void paint(TuiWin *win)
{
    CaChWin *w = tui_win_data(win);
    const int wide = tui_win_width(win);
    const int block = scr_caps()->tier < 2 && !scr_caps()->colors &&
        scr_caps()->line_draw;
    const u8 *ch, *look;
    ScrAttr attr[CH_L_SERIES + CH_WEDGES], a;
    u8 blank[32];
    int y, y1, x, x1;

    memset(blank, ' ', sizeof blank);
    for (x = 0; x < (int)GUS_COUNT(attr); x++)
        attr[x] = attr_of((u8)x);
    for (tw_dirty_rows(win, &y, &y1); y < y1; y++) {
        x = 0;
        if (w->cells != NULL && y < w->rows) {
            ch = plane(w, 0) + (u16)y * (u16)w->cols;
            look = plane(w, 1) + (u16)y * (u16)w->cols;
            for (; x < w->cols; x = x1) {
                /* A VT100 has no block: a blank in reverse. With colours
                 * the driver does that. */
                const int solid = block && ch[x] == SG_BLOCK;

                a = attr[look[x] & CH_L_MASK];
                x1 = run_end(ch, look, x, solid ? GUS_MIN(w->cols, x +
                             (int)sizeof blank) : w->cols, block, attr);
                if (solid)
                    a = SCR_ATTR(SCR_ATTR_COLOR(a), SCR_REVERSE);
                tw_putn(win, x, y, solid ? blank : ch + x, x1 - x, a);
            }
        }
        if (x < wide)
            tw_fill(win, x, y, wide - x, 1, ' ', tui_attr(TR_TEXT));
    }
}

/* ================= the dialog ================= */

typedef struct Ask {
    CaBook *b;
    u8 sheet;
    CaChart c;
} Ask;

static void refuse(TuiDlg *d, u16 text, int id)
{
    tui_msgbox(tui_str(STR_CA_CHART), tui_str(text), TUI_MB_OK);
    tui_dlg_focus(d, id);
}

/* The fields into a->c. 0 if one is wrong: then the user is told. */
static int read_fields(TuiDlg *d, Ask *a)
{
    static const struct {
        int id;
        char key[8];
        u16 bad;
    } word[] = {
        { ID_CA_CH_TITLE, "title", 0 },
        { ID_CA_CH_XTITLE, "xtitle", 0 },
        { ID_CA_CH_YTITLE, "ytitle", 0 },
        { ID_CA_CH_FORMAT, "format", STR_CA_BAD_FORMAT },
        { ID_CA_CH_XFORMAT, "xformat", STR_CA_BAD_FORMAT },
        { ID_CA_CH_MIN, "min", STR_CA_CH_NUMBER },
        { ID_CA_CH_MAX, "max", STR_CA_CH_NUMBER },
        { ID_CA_CH_STEP, "step", STR_CA_CH_NUMBER }
    };
    char buf[64];
    CaChart *c = &a->c;
    u16 i;
    int row, col;

    c->d.kind = (u8)(tui_dlg_get_radio(d, ID_CA_CH_BAR) - ID_CA_CH_BAR);
    tui_dlg_get_text(d, ID_CA_CH_RANGE, buf, sizeof buf);
    if (ca_range_parse(a->b, buf, a->sheet, &c->r) != GE_OK) {
        refuse(d, STR_CA_BAD_RANGE, ID_CA_CH_RANGE);
        return 0;
    }
    if (c->r.sheet != a->sheet) {
        refuse(d, STR_CA_CH_SHEET, ID_CA_CH_RANGE);
        return 0;
    }
    c->by_rows = (u8)(tui_dlg_get_radio(d, ID_CA_CH_COLS) == ID_CA_CH_ROWS);
    row = tui_dlg_get_check(d, ID_CA_CH_FROW);
    col = tui_dlg_get_check(d, ID_CA_CH_FCOL);
    c->names = (u8)(c->by_rows ? col : row);
    c->labels = (u8)(c->by_rows ? row : col);
    c->d.flags = (u8)(tui_dlg_get_check(d, ID_CA_CH_LEGEND) ? CH_F_LEGEND
                                                            : 0);
    for (i = 0; i < GUS_COUNT(word); i++) {
        tui_dlg_get_text(d, word[i].id, buf, sizeof buf);
        if (ch_desc_set(&c->d, word[i].key, buf) != 1) {
            refuse(d, word[i].bad ? word[i].bad : STR_CA_CH_LONG, word[i].id);
            return 0;
        }
    }
    if ((c->d.flags & (CH_F_MIN | CH_F_MAX)) == (CH_F_MIN | CH_F_MAX) &&
        fm_cmp(&c->d.min, &c->d.max) >= 0) {
        refuse(d, STR_CA_CH_SCALE, ID_CA_CH_MIN);
        return 0;
    }
    ca_chart_data(c);
    if (c->data.series > (c->d.kind == CH_PIE ? 1 : CH_SERIES)) {
        refuse(d, c->d.kind == CH_PIE ? STR_CA_CH_ONE : STR_CA_CH_MANY,
               ID_CA_CH_RANGE);
        return 0;
    }
    return 1;
}

static int proc(TuiDlg *d, int msg, int id, void *ctx)
{
    /* OK does not end the dialog while something is wrong. */
    return msg == TUI_DM_BUTTON && id == IDOK && !read_fields(d, ctx);
}

static void put_number(TuiDlg *d, int id, const FmNum *n, int on)
{
    char buf[FM_NUMTEXT];

    if (on) {
        (void)fm_num_text(n, buf);
        tui_dlg_set_text(d, id, buf);
    }
}

/* Asks for all about a chart. Returns GE_OK with the answers in a->c. */
static int ask(Ask *a)
{
    TuiDlg *d = tui_dlg_create(DLG_CA_CHART, proc, a);
    const CaChart *c = &a->c;
    const char *was;
    char buf[24];
    int id;

    if (d == NULL) {
        tui_error(tui_str(STR_CA_CANNOT_ASK), GE_NOMEM);
        return GE_NOMEM;
    }
    tui_dlg_set_radio(d, ID_CA_CH_BAR + c->d.kind);
    (void)ca_range_text(a->b, &c->r, 0, 0, buf, sizeof buf);
    tui_dlg_set_text(d, ID_CA_CH_RANGE, buf);
    tui_dlg_set_radio(d, c->by_rows ? ID_CA_CH_ROWS : ID_CA_CH_COLS);
    tui_dlg_set_check(d, ID_CA_CH_FROW, c->by_rows ? c->labels : c->names);
    tui_dlg_set_check(d, ID_CA_CH_FCOL, c->by_rows ? c->names : c->labels);
    tui_dlg_set_check(d, ID_CA_CH_LEGEND, c->d.flags & CH_F_LEGEND);
    tui_dlg_set_text(d, ID_CA_CH_TITLE, c->d.title);
    tui_dlg_set_text(d, ID_CA_CH_XTITLE, c->d.xtitle);
    tui_dlg_set_text(d, ID_CA_CH_YTITLE, c->d.ytitle);
    tui_dlg_set_text(d, ID_CA_CH_FORMAT, c->d.fmt);
    tui_dlg_set_text(d, ID_CA_CH_XFORMAT, c->d.xfmt);
    put_number(d, ID_CA_CH_MIN, &c->d.min, c->d.flags & CH_F_MIN);
    put_number(d, ID_CA_CH_MAX, &c->d.max, c->d.flags & CH_F_MAX);
    put_number(d, ID_CA_CH_STEP, &c->d.step, c->d.flags & CH_F_STEP);
    was = tui_help_context("calc.charts");
    id = tui_dlg_run(d);
    tui_help_context(was);
    tui_dlg_free(d);
    return id == IDOK ? GE_OK : GE_CANCEL;
}

/* Writes a chart into the workbook. */
static int store(CaDoc *d, u8 sheet, u16 no, const CaChart *c)
{
    char key[CA_CHART_KEY];
    char *buf = mem_palloc(CA_PROP_MAX);
    CaEdit e;
    int rc = GE_NOMEM;

    ca_chart_key(key, no);
    if (buf != NULL)
        rc = c == NULL ? GE_OK : ca_chart_text(c, ca_prop(d->b, sheet, key),
                                               buf, CA_PROP_MAX);
    if (rc == GE_OK) {
        ca_begin(&e, d->doc);
        ca_set_prop(&e, sheet, key, c != NULL ? buf : NULL);
        rc = ca_end(&e);
    }
    mem_pfree(buf);
    return ca_changed_rc(ca_win_of(d), rc);
}

static int edit(CaDoc *d, u8 sheet, u16 no)
{
    Ask *a = mem_palloc(sizeof *a);
    int rc = GE_NOMEM;

    if (a != NULL) {
        a->b = d->b;
        a->sheet = sheet;
        rc = ca_chart_read(&a->c, d->b, sheet, no);
        if (rc == GE_OK)
            rc = ask(a);
        if (rc == GE_OK)
            rc = store(d, sheet, no, &a->c);
        mem_pfree(a);
    }
    return rc;
}

/* ================= the window ================= */

/* "Chart 2: Sales - COSTS.GC" */
static void title(CaChWin *w)
{
    char name[OS_NAME_MAX], buf[100];

    ca_doc_name(w->d, name, sizeof name);
    gus_fmt(buf, sizeof buf, tui_str(STR_CA_CH_WINDOW), (unsigned)w->no,
            ca_sheet(w->d->b, w->sheet) != NULL
            ? ca_sheet(w->d->b, w->sheet)->name : "", name);
    tui_win_set_title(w->win, buf);
}

void ca_chart_titles(const CaDoc *d)
{
    CaChWin *w;

    for (w = wins; w != NULL; w = w->next)
        if (w->d == d)
            title(w);
}

static int print(CaChWin *w, const char *path, int fmt)
{
    return ca_print(w->d, w->sheet, NULL, w->no, path, fmt, NULL, 1);
}

static int draw(void *ctx, PrOut *o, PrLen x, PrLen y, PrLen wide,
                PrLen high)
{
    const CaChart *c = ctx;

    return ch_print(&c->d, &c->data, o, x, y, wide, high);
}

/* The chart alone, as a picture. GE_UNSUPPORTED: the type is none. */
static int picture(CaChWin *w, const char *path, const char *type, int size)
{
    PrDrawing p;
    int rc = ca_calculate(w->d->b);

    if (rc == GE_OK && (w->c.b == NULL || w->err == GE_NOTFOUND ||
                        w->err == GE_RANGE)) {
        tui_msgbox(tui_str(STR_CA_EXPORT), tui_str(reason(w)), TUI_MB_OK);
        return GE_NOTFOUND;
    }
    memset(&p, 0, sizeof p);
    p.type = type;
    p.size = size;
    p.title = w->c.d.title;
    p.draw = draw;
    p.ctx = &w->c;
    p.progress = tui_progress_update;
    if (rc == GE_OK) {
        ca_chart_data(&w->c);
        tui_progress_begin(tui_str(STR_CA_EXPORT), os_path_base(path));
        rc = pr_pic_save(&p, path);
        tui_progress_end();
    }
    if (rc == GE_OK)
        app_notifyf(tui_str(STR_X_WRITTEN), os_path_base(path));
    else if (rc == GE_CANCEL)
        tui_status_msg(tui_str(STR_CA_CANCELLED));
    else if (rc != GE_UNSUPPORTED)
        ca_error(STR_CA_CANNOT_EXPORT, os_path_base(path), rc);
    return rc;
}

static int export_(CaChWin *w, const char *path)
{
    char *const buf = ca_room->export_path;
    static u8 last, size = 1;
    TuiExport x;
    const char *type;
    int rc, fmt;

    memset(&x, 0, sizeof x);
    if (path != NULL) {         /* from a macro: the extension decides */
        rc = os_path_abs(buf, GUS_PATH_MAX, path);
        if (rc != GE_OK)
            return rc;
        type = os_path_ext(buf);
    } else {
        x.title = STR_CA_CH_X_TITLE;
        x.types = STR_CA_CH_X_TYPES;
        x.opts = TUI_XO_DOTS;
        x.dots = size;
        x.type = last;
        ca_doc_path_for(w->d, buf, GUS_PATH_MAX, "pdf");
        if (tui_export_dialog(&x, buf, GUS_PATH_MAX) != IDOK)
            return GE_CANCEL;
        last = (u8)x.type;
        size = x.dots;
        type = x.ext;
    }
    rc = picture(w, buf, type, size);
    if (rc != GE_UNSUPPORTED)
        return rc;
    /* Not a picture: a page with the chart. */
    fmt = ca_format_by(type);
    if (fmt < CF_PS) {
        tui_msgbox(tui_str(STR_CA_EXPORT), tui_str(STR_CA_CH_EXPORT),
                   TUI_MB_OK);
        return GE_UNSUPPORTED;
    }
    return print(w, buf, fmt);
}

static int kind_of(u16 cmd)
{
    return cmd == CMD_CALC_CHART_BAR ? CH_BAR
        : cmd == CMD_CALC_CHART_LINE ? CH_LINES
        : cmd == CMD_CALC_CHART_SCATTER ? CH_SCATTER
        : cmd == CMD_CALC_CHART_PIE ? CH_PIE : -1;
}

/* Another kind with one key. */
static int set_kind(CaChWin *w, int kind)
{
    CaChart *c = mem_palloc(sizeof *c);
    int rc = GE_NOMEM;

    if (c != NULL) {
        rc = ca_chart_read(c, w->d->b, w->sheet, w->no);
        c->d.kind = (u8)kind;
        if (rc == GE_OK)
            rc = store(w->d, w->sheet, w->no, c);
        mem_pfree(c);
    }
    return rc;
}

static int command(TuiWin *win, u16 cmd, const TuiArg *arg)
{
    CaChWin *w = tui_win_data(win);
    CaDoc *d = w->d;
    CaWin *sheet = ca_win_of(d);
    const int edits = cmd == CMD_CALC_CHART_EDIT || kind_of(cmd) >= 0 ||
        cmd == CMD_CALC_CHART_DELETE;
    int rc;

    d->asked = 0;
    if (edits && !ca_can_edit(sheet))
        return GE_PERM;
    if (kind_of(cmd) >= 0)
        return set_kind(w, kind_of(cmd));
    switch (cmd) {
    case CMD_CALC_CHART_EDIT:
        return edit(d, w->sheet, w->no);
    case CMD_CALC_CHART_DELETE:
    case CMD_EDIT_DELETE:
        if (!ca_can_edit(sheet))
            return GE_PERM;
        rc = store(d, w->sheet, w->no, NULL);
        if (rc == GE_OK) {
            app_undo_msgf(tui_str(STR_CA_CH_DELETED));
            (void)tui_win_close(win);
        }
        return rc;
    case CMD_FILE_PRINT:
        return print(w, NULL, ca_print_format());
    case CMD_FILE_EXPORT:
        return export_(w, arg != NULL ? arg->str : NULL);
    case CMD_FILE_CLOSE:
        (void)tui_win_close(win);
        return GE_OK;
    case CMD_CALC_CHART_CELLS:
        if (w->c.b != NULL) {
            tui_win_activate(sheet->win);
            ca_select(sheet, &w->c.r);
        }
        return GE_OK;
    case CMD_EDIT_UNDO:
    case CMD_EDIT_REDO:
    case CMD_FILE_NEW:
    case CMD_FILE_OPEN:
    case CMD_FILE_SAVE:
    case CMD_FILE_SAVEAS:
    case CMD_FILE_PAGESETUP:
    case CMD_CALC_NOW:
        return ca_command(sheet, cmd, arg);
    }
    return GE_UNSUPPORTED;
}

static u8 cmd_state(TuiWin *win, u16 cmd)
{
    const CaChWin *w = tui_win_data(win);
    const int kind = kind_of(cmd);
    int on = 1, check = 0;

    switch (cmd) {
    case CMD_CALC_CHART_EDIT:
    case CMD_CALC_CHART_DELETE:
    case CMD_EDIT_DELETE:
        on = !doc_read_only(w->d->doc);
        break;
    case CMD_FILE_PRINT:
    case CMD_FILE_EXPORT:
    case CMD_FILE_CLOSE:
    case CMD_CALC_CHART_CELLS:
        break;
    case CMD_EDIT_UNDO:
    case CMD_EDIT_REDO:
    case CMD_FILE_NEW:
    case CMD_FILE_OPEN:
    case CMD_FILE_SAVE:
    case CMD_FILE_SAVEAS:
    case CMD_FILE_PAGESETUP:
    case CMD_CALC_NOW:
        return ca_cmd_state(ca_win_of(w->d), cmd);
    default:
        if (kind < 0)
            return TUI_CS_UNKNOWN;
        on = !doc_read_only(w->d->doc);
        check = w->c.b != NULL && w->c.d.kind == kind;
    }
    return (u8)((on ? TUI_CS_ENABLED : 0) | (check ? TUI_CS_CHECKED : 0));
}

/* Linear mode: its name; the numbers when it opens or is read. */
static void line(CaChWin *w, u16 what)
{
    const u16 size = 4000;
    char *buf = mem_palloc(size);

    if (buf == NULL || w->cells == NULL || what == TUI_LN_WHERE) {
        mem_pfree(buf);
        return;
    }
    if (w->state == CS_DUE)
        begin(w);
    if (w->err != GE_OK ||
        ch_text(&w->c.d, &w->c.data, tui_str(STR_LN_CHART),
                (u16)(what == TUI_LN_HERE ? 0 : 0xFFFF), buf, size) != GE_OK)
        gus_strlcpy(buf, tui_str(reason(w)), size);
    if (what == TUI_LN_HERE) {
        tui_line(buf, -1, w->no);
    } else {
        tui_say(buf);
        tui_said();
    }
    mem_pfree(buf);
}

static int event(TuiWin *win, const TuiEvent *ev)
{
    CaChWin *w = tui_win_data(win);
    char buf[100];

    switch (ev->type) {
    case TUI_EV_FOCUS:
        gus_fmt(buf, sizeof buf, tui_str(STR_CA_CH_HINT), tui_esc_name());
        tui_status_hint(buf);
        break;
    case TUI_EV_BLUR:
        tui_status_hint("");
        break;
    case TUI_EV_RESIZE:
        place(w);
        return 1;
    case TUI_EV_KEY:
        if (ev->key == SK_ESC) {
            (void)tui_win_close(win);
            return 1;
        }
        if (ev->key == SK_ENTER || ev->key == SK_KP_ENTER) {
            (void)tui_cmd(CMD_CALC_CHART_EDIT, NULL);
            return 1;
        }
        break;
    case TUI_EV_LINE:
        line(w, ev->key);
    }
    return 0;
}

static void destroy(TuiWin *win)
{
    CaChWin *w = tui_win_data(win), **p;

    for (p = &wins; *p != w; p = &(*p)->next)
        ;
    *p = w->next;
    ca_chart_windows--;
    mem_pfree(w->cells);
    mem_pfree(w);
}

static const TuiWinClass chart_class = {
    "chart", KC_CHART, MENU_CHART, paint, event, command, cmd_state,
    NULL, destroy, idle
};

void ca_charts_close(const CaDoc *d)
{
    CaChWin *w, *next;

    for (w = wins; w != NULL; w = next) {
        next = w->next;
        if (w->d == d)
            (void)tui_win_close(w->win);
    }
}

int ca_chart_open(CaDoc *d, u8 sheet, u16 no)
{
    CaChWin *w;

    for (w = wins; w != NULL; w = w->next)
        if (w->d == d && w->sheet == sheet && w->no == no) {
            tui_win_activate(w->win);
            return GE_OK;
        }
    w = mem_pcalloc(sizeof *w);
    if (w == NULL)
        return GE_NOMEM;
    w->d = d;
    w->sheet = sheet;
    w->no = no;
    w->win = tui_win_open(&chart_class, "", 0, 0, 0, 0,
                          TW_FRAME | TW_MOVABLE | TW_SIZABLE, w);
    if (w->win == NULL) {
        mem_pfree(w);
        return GE_NOMEM;
    }
    w->next = wins;
    wins = w;
    ca_chart_windows++;
    title(w);
    place(w);
    draw_now(w);
    return GE_OK;
}

/* ================= commands of the sheet ================= */

/* The cells around the cursor that hang together, if none are selected. */
static void around(CaWin *w, FmRange *r)
{
    CaStore *st = &ca_sheet(w->d->b, w->sheet)->st;
    FmRange u, edge;
    FmCell at;
    int side, grown;
    u8 flags;

    ca_sel(w, r);
    if (!ca_st_used(st, CA_FILLED, &u))
        return;
    if (w->sel) {
        r->r1 = GUS_MAX(GUS_MIN(r->r1, u.r1), r->r0);
        r->c1 = GUS_MAX(GUS_MIN(r->c1, u.c1), r->c0);
        return;
    }
    do {
        for (side = grown = 0; side < 4; side++) {
            edge = *r;
            if (side == 0 ? r->r0 <= u.r0 : side == 1 ? r->r1 >= u.r1
                : side == 2 ? r->c0 <= u.c0 : r->c1 >= u.c1)
                continue;
            if (side == 0)
                edge.r0 = edge.r1 = (u16)(r->r0 - 1);
            else if (side == 1)
                edge.r0 = edge.r1 = (u16)(r->r1 + 1);
            else if (side == 2)
                edge.c0 = edge.c1 = (u8)(r->c0 - 1);
            else
                edge.c0 = edge.c1 = (u8)(r->c1 + 1);
            at.sheet = r->sheet;
            at.row = edge.r0;
            at.col = edge.c0;
            if (!ca_st_next(st, &edge, &at, CA_FILLED, &flags))
                continue;
            r->r0 = GUS_MIN(r->r0, edge.r0);
            r->r1 = GUS_MAX(r->r1, edge.r1);
            r->c0 = GUS_MIN(r->c0, edge.c0);
            r->c1 = GUS_MAX(r->c1, edge.c1);
            grown = 1;
        }
    } while (grown);
}

/* arg: the kind and the rest of a description, from a macro. */
int ca_chart_new(CaWin *w, const char *arg)
{
    Ask *a = mem_palloc(sizeof *a);
    char *text = NULL;
    CaDoc *d = w->d;
    FmRange r;
    const u8 sheet = w->sheet;
    u16 no = 1;
    int rc = GE_NOMEM;

    if (a == NULL)
        return ca_changed_rc(w, rc);
    around(w, &r);
    a->b = d->b;
    a->sheet = sheet;
    ca_chart_guess(&a->c, d->b, &r);
    if (arg != NULL) {
        text = mem_palloc(CA_PROP_MAX);
        rc = text == NULL ? GE_NOMEM
            : ca_chart_text(&a->c, NULL, text, CA_PROP_MAX);
        /* What comes later in the line counts. */
        if (rc == GE_OK) {
            gus_strlcat(text, " ", CA_PROP_MAX);
            if (gus_strlcat(text, arg, CA_PROP_MAX) >= CA_PROP_MAX)
                rc = GE_TOOBIG;
        }
        if (rc == GE_OK)
            rc = ca_chart_parse(&a->c, d->b, sheet, text);
        mem_pfree(text);
    } else {
        rc = ask(a);
    }
    if (rc == GE_OK && d->b->grants != NULL) {
        no = ca_grant_take(d->b, "chart");
        if (no == CA_NO_NUMBER) {
            tui_msgbox(tui_str(STR_CA_CALCNAME), tui_str(STR_CA_NO_NUMBER),
                       TUI_MB_OK);
            rc = CA_RC_NO_NUMBER;
        }
    }
    if (rc == GE_OK) {
        while (d->b->grants == NULL &&
               ca_chart_next(d->b, sheet, (u16)(no - 1)) == no)
            no++;                       /* the first number that is free */
        rc = store(d, sheet, no, &a->c);
    }
    mem_pfree(a);
    if (rc == GE_OK) {
        rc = ca_chart_open(d, sheet, no);
        if (rc != GE_OK)
            tui_error(tui_str(STR_CA_CANNOT_WINDOW), rc);
    }
    return rc;
}

/* ---- the list ---- */

typedef struct List {
    CaDoc *d;
    u8 sheet;
    u16 count;
} List;

static u16 number_at(const List *l, u16 row)
{
    u16 no = ca_chart_next(l->d->b, l->sheet, 0);

    while (row-- > 0 && no != 0)
        no = ca_chart_next(l->d->b, l->sheet, no);
    return no;
}

static void list_row(void *ctx, u16 row, char *buf, u16 size)
{
    const List *l = ctx;
    CaChart *c = mem_palloc(sizeof *c);
    char range[24];
    const u16 no = number_at(l, row);

    buf[0] = 0;
    if (c != NULL && ca_chart_read(c, l->d->b, l->sheet, no) == GE_OK) {
        (void)ca_range_text(l->d->b, &c->r, 0, 0, range, sizeof range);
        gus_fmt(buf, size, "%3u  %-14s %s", (unsigned)no, range, c->d.title);
    } else {
        gus_fmt(buf, size, "%3u", (unsigned)no);
    }
    mem_pfree(c);
}

static int list_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    (void)ctx;
    if (msg == TUI_DM_ACTIVATE)
        tui_dlg_end(d, IDOK);
    if (msg == TUI_DM_BUTTON && id == ID_CA_CH_DROP)
        tui_dlg_end(d, id);
    return 0;
}

int ca_chart_list(CaWin *w)
{
    TuiDlg *d;
    const char *was;
    List l;
    u16 no;
    int id;

    l.d = w->d;
    l.sheet = w->sheet;
    l.count = 0;
    for (no = 0; (no = ca_chart_next(w->d->b, w->sheet, no)) != 0; )
        l.count++;
    if (l.count == 0) {
        tui_status_msg(tui_str(STR_CA_CH_NOT_ANY));
        return GE_NOTFOUND;
    }
    if (l.count == 1)
        return ca_chart_open(w->d, w->sheet, number_at(&l, 0));
    d = tui_dlg_create(DLG_CA_CHARTS, list_proc, &l);
    if (d == NULL)
        return ca_changed_rc(w, GE_NOMEM);
    tui_dlg_list(d, ID_CA_CH_LIST, l.count, list_row, &l);
    was = tui_help_context("calc.charts");
    id = tui_dlg_run(d);
    no = number_at(&l, tui_dlg_get_sel(d, ID_CA_CH_LIST));
    tui_help_context(was);
    tui_dlg_free(d);
    if (no == 0 || (id != IDOK && id != ID_CA_CH_DROP))
        return GE_CANCEL;
    if (id == IDOK)
        return ca_chart_open(w->d, w->sheet, no);
    return ca_can_edit(w) ? store(w->d, w->sheet, no, NULL) : GE_PERM;
}
