/* caprint.c -- a sheet as pages: printing and export.
 *
 * The columns are cut into strips that fit the width of the page; each strip
 * is a table for the print core (PrSource), one row of cells a paragraph, in
 * Courier. Without a grid a row is one piece of text with blanks, so that a
 * long text can run over empty cells as on the screen; with a grid each cell
 * is a column of the table, twelve on a page at most. The charts of the
 * sheet follow the cells, then its notes. Rows that are hidden are not
 * printed. */
#include "ca_ui.h"
#include "ca_chart.h"
#include "ca_rule.h"
#include "ca_more.h"
#include "gusres.h"

#define OUT_BUF 4096U
#define CHARS_MAX 250U          /* on a line */
#define SIZE PR_PT(10)
#define PITCH 6000L             /* of Courier in this size */
#define PITCH_FIXED 7200L       /* of a line printer */
#define PAD PR_PT(8)            /* what the print core leaves in a cell */

enum { CP_BREAK, CP_HEADS, CP_TITLES, CP_ROWS, CP_CHARTS, CP_NOTES,
       CP_END };

const PrDriver *ca_driver(int fmt)
{
    return fmt == CF_PS ? &pr_drv_ps : fmt == CF_PDF ? &pr_drv_pdf
        : fmt == CF_PCL ? &pr_drv_pcl : &pr_drv_text;
}

int ca_print_format(void)
{
    int f = ca_format_name(app_setting("print.driver", "ps"));

    return f == CF_TEXT || f == CF_PCL ? f : CF_PS;
}

/* ================= the source ================= */

static u16 width_of(const CaPages *p, u16 c)
{
    u16 w = ca_col_width(ca_sheet(p->b, p->sheet), c);

    return GUS_MIN(w, p->cols);
}

/* The strip of columns that begins at c0. */
static void strip(CaPages *p, u16 c0)
{
    u16 used = (u16)(p->heads ? CA_LABEL : 0), n = 0, w;

    p->c0 = p->c1 = c0;
    for (; c0 <= p->r.c1; c0++, n++) {
        w = (u16)(width_of(p, c0) + (p->grid ? 2 : 0));
        if (n > 0 && (used + w > p->cols ||
                      (p->grid && n + p->heads >= PR_MAX_COLS)))
            break;
        used = (u16)(used + w);
        p->c1 = c0;
    }
}

static int rewind_(void *ctx)
{
    CaPages *p = ctx;

    strip(p, p->r.c0);
    p->part = CP_HEADS;
    if (p->alone)
        p->part = CP_CHARTS;
    else
        p->chart = 0;
    p->row = 0;
    p->note = 0;
    p->given = 0;
    return GE_OK;
}

/* The next note of a cell that is printed: sets note, 0 at the end. */
static void next_note(CaPages *p)
{
    const CaRule *q = NULL;
    u16 was = p->note;

    p->note = 0;
    while (p->notes && (q = ca_rule_next(p->b, CR_NOTE, p->sheet, q)) != NULL)
        if (q->no > was && q->r.r0 >= p->r.r0 && q->r.r0 <= p->r.r1 &&
            q->r.c0 >= p->r.c0 && q->r.c0 <= p->r.c1) {
            p->note = q->no;
            break;
        }
}

/* What comes next: sets part and row. */
static void advance(CaPages *p)
{
    for (;;) {
        switch (p->part) {
        case CP_BREAK:
            p->part = CP_HEADS;
            return;
        case CP_CHARTS:
            p->chart = p->alone ? 0 : ca_chart_next(p->b, p->sheet, p->chart);
            if (p->chart)
                return;
            p->part = CP_NOTES;         /* fall through */
        case CP_NOTES:
            if (p->alone)
                p->note = 0;
            else
                next_note(p);
            if (p->note == 0)
                p->part = CP_END;
            return;
        case CP_HEADS:
            p->part = CP_TITLES;
            p->row = p->t0;
            if (p->t0 <= p->t1)
                return;
            p->part = CP_ROWS;
            p->row = p->r.r0;
            break;
        case CP_TITLES:
            if (p->t0 <= p->t1 && p->row < p->t1) {
                p->row++;
                return;
            }
            p->part = CP_ROWS;
            p->row = p->r.r0;
            break;
        default:
            if (p->row == p->r.r1) {
                if (p->c1 == p->r.c1) {
                    if (p->charts)
                        p->chart = ca_chart_next(p->b, p->sheet, 0);
                    p->part = CP_CHARTS;
                    if (p->chart)
                        return;
                    p->part = CP_NOTES;
                    next_note(p);
                    if (p->note == 0)
                        p->part = CP_END;
                    return;
                }
                strip(p, (u16)(p->c1 + 1));
                p->part = CP_BREAK;
                return;
            }
            p->row++;
        }
        /* a row of the body, unless it is one of the titles */
        while (p->row < p->r.r1 &&
               ((p->row >= p->t0 && p->row <= p->t1) ||
                ca_hidden(ca_sheet(p->b, p->sheet), p->row)))
            p->row++;
        if (p->row < p->t0 || p->row > p->t1)
            return;
    }
}

static void put(CaPages *p, u16 x, const char *s, u16 n, u8 flag)
{
    u16 i;

    for (i = 0; i < n && x < CHARS_MAX; i++, x++) {
        p->text[x] = (char)((u8)s[i] < ' ' ? ' ' : s[i]);
        p->text[CHARS_MAX + x] = (char)flag;
    }
}

/* The flags of print runs for those on the screen: a colour or reverse is
 * bold on paper. */
static u8 cond_flags(CaPages *p, u16 k)
{
    FmCell at;
    u8 f;

    if (p->b->rules == NULL)
        return 0;
    at.sheet = p->sheet;
    at.row = p->row;
    at.col = (u8)k;
    f = ca_cond_flags(p->b, &at);
    return (u8)((f & (CF_BOLD | CF_COLOR | CF_REVERSE) ? PR_R_BOLD : 0) |
                (f & CF_UNDER ? PR_R_UNDER : 0));
}

/* The characters of a row (or of the letters above) in p->text, tabs between
 * the columns of a grid. Returns how many. */
static u16 make_row(CaPages *p)
{
    char *buf = p->text + 2 * CHARS_MAX;
    CaSheet *s = ca_sheet(p->b, p->sheet);
    CaCell c;
    u16 x = 0, k, n, wide, room, at, next, last = 0;
    u8 align, flag;
    const CaLook *look;

    memset(p->text, ' ', CHARS_MAX);
    memset(p->text + CHARS_MAX, 0, CHARS_MAX);
    if (p->heads) {
        if (p->part != CP_HEADS) {
            n = (u16)gus_utoa(p->row + 1UL, buf);
            put(p, (u16)(CA_LABEL - 1 - n), buf, n, 0);
        }
        x = CA_LABEL;
        if (p->grid)
            p->text[x - 1] = '\t';
    }
    for (k = p->c0; k <= p->c1; k++) {
        wide = room = width_of(p, k);
        next = (u16)(x + wide + (p->grid && k < p->c1));
        at = x;
        if (p->part == CP_HEADS) {
            n = (u16)fm_col_name(k, buf);
            at = (u16)(x + (wide - GUS_MIN(n, wide)) / 2);
            flag = 0;
        } else {
            if (ca_st_value(&s->st, p->row, k, &c) &&
                c.v.type != FMV_EMPTY) {
                if ((c.v.type == FMV_INT || c.v.type == FMV_NUM) && wide > 1)
                    room--;
                n = ca_show(p->b, s, k, &c, room, buf, FM_TEXT_MAX + 1,
                            &align);
                look = ca_look_get(p->b, ca_look_at(s, k, c.look));
                flag = (u8)((look->bits & CL_BOLD ? PR_R_BOLD : 0) |
                            cond_flags(p, k));
                if (n <= room)
                    at = (u16)(x + (align == FM_ALIGN_RIGHT ? room - n
                                    : align == FM_ALIGN_CENTER
                                    ? (wide - n) / 2 : 0));
                else if (!p->grid)
                    /* over the empty cells at its right */
                    for (; k < p->c1 && room < n; k++) {
                        if (ca_st_value(&s->st, p->row, (u16)(k + 1), &c) &&
                            c.v.type != FMV_EMPTY)
                            break;
                        wide = width_of(p, (u16)(k + 1));
                        room = (u16)(room + wide);
                        next = (u16)(next + wide);
                    }
                n = GUS_MIN(n, room);
            } else {
                n = 0;
                flag = 0;
            }
        }
        if (n) {
            put(p, at, buf, n, flag);
            last = (u16)(at + n);
        }
        if (p->grid && k < p->c1 && next <= CHARS_MAX) {
            p->text[next - 1] = '\t';
            last = next;
        }
        x = next;
    }
    if (p->heads)
        last = GUS_MAX(last, CA_LABEL);
    return GUS_MIN(last, CHARS_MAX);
}

/* Draws a chart into its place. One that has nothing to show leaves it
 * empty. */
static int draw(void *ctx, u16 no, PrOut *o, PrLen x, PrLen y, PrLen w,
                PrLen h)
{
    CaPages *p = ctx;
    CaChart *c = mem_palloc(sizeof *c);
    int rc = c != NULL ? ca_chart_read(c, p->b, p->sheet, no) : GE_NOMEM;

    if (rc == GE_OK)
        rc = ch_print(&c->d, &c->data, o, x, y, w, h);
    mem_pfree(c);
    return rc == GE_NOTFOUND || rc == GE_RANGE || rc == GE_TOOBIG ||
        rc == GE_FORMAT ? GE_OK : rc;
}

static u16 row_len, row_at;     /* of p->text: what next_run has given */

/* A note as a paragraph: "B12  who  when: what". */
static void put_note(CaPages *p)
{
    char *const s = p->text;
    const CaRule *q = NULL;
    FmRange r;
    u16 n;

    while ((q = ca_rule_next(p->b, CR_NOTE, p->sheet, q)) != NULL)
        if (q->no == p->note)
            break;
    if (q == NULL)
        return;
    r = q->r;
    (void)ca_range_text(p->b, &r, 0, 0, s, 24);
    gus_strlcat(s, "  ", 30);
    n = (u16)strlen(s);
    (void)ca_word(q->text, "by", s + n, 40);
    gus_strlcat(s, "  ", 80);
    n = (u16)strlen(s);
    (void)ca_word(q->text, "on", s + n, 24);
    gus_strlcat(s, ": ", 120);
    n = (u16)strlen(s);
    (void)ca_word(q->text, "text", s + n, CA_NOTE_MAX);
    row_len = (u16)strlen(s);
}

static int next_para(void *ctx, PrPara *q)
{
    CaPages *p = ctx;
    PrLen cw = p->fixed ? PITCH_FIXED : PITCH;
    u16 k;
    u8 n = 0;

    if (p->given)
        advance(p);
    if (p->part == CP_HEADS && !p->heads)
        advance(p);
    p->given = 1;
    if (p->part == CP_END) {
        p->given = 0;
        return GE_EOF;
    }
    memset(q, 0, sizeof *q);
    q->font = PR_COURIER;
    q->size = SIZE;
    q->leading = PR_PT(12);
    row_len = row_at = 0;
    if (p->part == CP_BREAK) {
        q->kind = PR_PARA_BREAK;
        return GE_OK;
    }
    if (p->part == CP_CHARTS) {
        q->kind = PR_PARA_DRAW;
        q->height = (p->page.width - p->page.left - p->page.right) / 8 * 5;
        q->space_before = PR_PT(18);
        q->draw = draw;
        q->draw_ctx = p;
        q->draw_arg = p->chart;
        return GE_OK;
    }
    if (p->part == CP_NOTES) {
        q->kind = PR_PARA_TEXT;
        q->indent_left = 4 * cw;
        q->indent_first = -4 * cw;
        q->space_before = p->fixed ? 0 : PR_PT(6);
        put_note(p);
        return GE_OK;
    }
    q->kind = PR_PARA_ROW;
    q->ncols = 1;
    if (p->grid) {
        if (p->heads)
            q->col_width[n++] = (CA_LABEL - 1) * cw + (p->fixed ? cw : PAD);
        for (k = p->c0; k <= p->c1; k++)
            q->col_width[n++] = width_of(p, k) * cw + (p->fixed ? cw : PAD);
        q->ncols = n;
        /* on a line printer lines between rows would take a line each */
        q->rules = (u8)(p->fixed ? 4 : 7);
        q->space_before = p->fixed ? 0 : PR_PT(1);
    }
    q->header_row = p->part != CP_ROWS;
    row_len = make_row(p);
    return GE_OK;
}

static int next_run(void *ctx, PrRun *r)
{
    CaPages *p = ctx;
    const char *fl = p->text + CHARS_MAX;
    u16 i = row_at;

    if (i >= row_len)
        return GE_EOF;
    if (p->part == CP_NOTES) {
        r->text = (const u8 *)p->text;
        r->len = row_at = row_len;
        r->flags = 0;
        return GE_OK;
    }
    while (i < row_len && fl[i] == fl[row_at])
        i++;
    r->text = (const u8 *)p->text + row_at;
    r->len = (u16)(i - row_at);
    r->flags = (u8)fl[row_at];
    row_at = i;
    return GE_OK;
}

/* "left|centre|right" */
static void parts(char to[3][48], const char *s)
{
    int i;
    u16 n;

    for (i = 0; i < 3; i++) {
        for (n = 0; *s && *s != '|'; s++)
            if (n < 47)
                to[i][n++] = *s;
        to[i][n] = 0;
        if (*s)
            s++;
    }
}

void ca_page_setup(const CaBook *b, u8 sheet, PrPage *page)
{
    const char *s = ca_prop(b, sheet, "page");

    (void)pr_page_parse(page, s != NULL ? s : app_setting("paper", "a4"));
    gus_strlcpy(page->title, ca_sheet(b, sheet)->name, sizeof page->title);
    if ((s = ca_prop(b, sheet, "header")) != NULL)
        parts(page->header, s);
    if ((s = ca_prop(b, sheet, "footer")) != NULL)
        parts(page->footer, s);
}

int ca_pages_begin(CaPages *p, CaBook *b, u8 sheet, const FmRange *r,
                   const char *date, int fixed)
{
    const char *s;
    char today[12];
    GusDate d;
    FmRange t;
    PrLen avail;
    u32 now;
    u16 k;

    memset(p, 0, sizeof *p);
    if (ca_sheet(b, sheet) == NULL)
        return GE_NOTFOUND;
    p->b = b;
    p->sheet = sheet;
    p->fixed = (u8)fixed;
    s = ca_prop(b, sheet, "print");
    if (r != NULL)
        p->r = *r;
    else if (s == NULL || ca_range_parse(b, s, sheet, &p->r) != GE_OK)
        ca_range_set(&p->r, sheet, 0, 0, FM_ROWS - 1, FM_COLS - 1);
    /* Nothing is printed for what is empty at the end. */
    if (!ca_st_used(&ca_sheet(b, sheet)->st, CA_FILLED, &t))
        ca_range_set(&t, sheet, 0, 0, 0, 0);
    p->r.r1 = GUS_MAX(GUS_MIN(p->r.r1, t.r1), p->r.r0);
    p->r.c1 = GUS_MAX(GUS_MIN(p->r.c1, t.c1), p->r.c0);
    /* The last one must show, as it ends each strip. */
    k = ca_row_shown(ca_sheet(b, sheet), p->r.r1, 1);
    p->r.r1 = k >= FM_ROWS ? p->r.r0 : GUS_MAX(k, p->r.r0);
    p->t0 = 1;
    s = ca_prop(b, sheet, "titles");
    if (s != NULL && ca_range_parse(b, s, sheet, &t) == GE_OK) {
        p->t0 = t.r0;
        p->t1 = (u16)GUS_MIN(t.r1, t.r0 + 19);
    }
    s = ca_prop(b, sheet, "lines");
    p->grid = s != NULL && gus_strstr(s, "grid", 0) != NULL;
    p->heads = s != NULL && gus_strstr(s, "heads", 0) != NULL;
    p->charts = r == NULL && (s == NULL ||
                              gus_strstr(s, "nocharts", 0) == NULL);
    p->notes = s != NULL && gus_strstr(s, "notes", 0) != NULL;
    ca_page_setup(b, sheet, &p->page);
    if (date == NULL) {
        now = os_time();
        gus_date_from_time(now + (u32)os_tz_offset(now), &d);
        gus_fmt_date(today, &d);
        date = today;
    }
    gus_strlcpy(p->page.date, date, sizeof p->page.date);
    avail = p->page.width - p->page.left - p->page.right;
    avail = fixed ? avail / PITCH_FIXED - 1 : (avail - PAD) / PITCH;
    p->cols = (u16)GUS_MAX(GUS_MIN(avail, (PrLen)CHARS_MAX - 1), 8);
    p->text = mem_palloc(2 * CHARS_MAX + FM_TEXT_MAX + 1);
    if (p->text == NULL)
        return GE_NOMEM;
    p->src.ctx = p;
    p->src.rewind = rewind_;
    p->src.next_para = next_para;
    p->src.next_run = next_run;
    return rewind_(p);
}

void ca_pages_chart(CaPages *p, u16 no)
{
    p->alone = 1;
    p->chart = no;
    (void)rewind_(p);
}

void ca_pages_end(CaPages *p)
{
    mem_pfree(p->text);
    p->text = NULL;
}

int ca_pages_flags(const CaPages *p)
{
    int i;

    for (i = 0; i < 3; i++)
        if (gus_strstr(p->page.header[i], "&P", 0) != NULL ||
            gus_strstr(p->page.footer[i], "&P", 0) != NULL)
            return PR_JOB_TWO_PASS;
    return 0;
}

/* ================= output ================= */

/* Before anything goes out all values must be right. */
int ca_calculate(CaBook *b)
{
    int rc = GE_OK;

    if (b->manual || !ca_calc_pending(b))
        return GE_OK;
    tui_progress_begin(tui_str(STR_CA_PRINT), tui_str(STR_CA_CALCULATING));
    while (rc == GE_OK && ca_calc_slice(b, os_ticks(), 200))
        rc = tui_progress_update(0);
    tui_progress_end();
    return rc;
}

static int run_job(CaPages *p, PrJob *j)
{
    const u32 all = (u32)(p->r.r1 - p->r.r0 + 1) * (p->r.c1 - p->r.c0 + 1U);
    u32 done;
    int rc;

    tui_progress_begin(tui_str(STR_CA_PRINT), tui_str(STR_CA_PRINTING));
    do {
        rc = pr_job_step(j, 20);
        /* columns that are done, and rows of this strip */
        done = (u32)(p->r.r1 - p->r.r0 + 1) * (p->c0 - p->r.c0);
        if (p->part == CP_ROWS)
            done += (u32)(p->row - p->r.r0) * (p->c1 - p->c0 + 1U);
        if (rc == GE_BUSY &&
            tui_progress_update((u16)(done / (all / 1000 + 1))) != GE_OK)
            rc = GE_CANCEL;
    } while (rc == GE_BUSY);
    tui_progress_end();
    return rc;
}

int ca_print(CaDoc *d, u8 sheet, const FmRange *r, u16 chart,
             const char *path, int fmt, const char *printer, int copies)
{
    CaPages *p = mem_palloc(sizeof *p);
    char name[OS_NAME_MAX];
    const PrDriver *drv = ca_driver(fmt);
    PrJob *j = NULL;
    OsFile f = -1;
    IoWr io;
    u8 *buf = NULL;
    u16 pages = 0;
    int rc, rc2;

    if (p == NULL)
        return ca_changed_rc(ca_win_of(d), GE_NOMEM);
    rc = ca_calculate(d->b);
    if (rc == GE_OK)
        rc = ca_pages_begin(p, d->b, sheet, r, NULL, drv->fixed_pitch);
    else
        p->text = NULL;
    if (rc == GE_OK && chart)
        ca_pages_chart(p, chart);
    if (rc == GE_OK && (buf = mem_palloc(OUT_BUF)) == NULL)
        rc = GE_NOMEM;
    if (rc == GE_OK) {
        f = path != NULL ? os_open(path, OS_WR | OS_CREATE | OS_TRUNC)
            : os_spool_open(printer);
        if (f < 0)
            rc = f;
    }
    if (rc == GE_OK) {
        io_wr_file(&io, f, buf, OUT_BUF);
        p->page.copies = (u16)copies;
        rc = pr_job_begin(&j, &p->src, &p->page, drv, &io, NULL,
                          ca_pages_flags(p));
        if (rc == GE_OK)
            rc = run_job(p, j);
        if (rc == GE_OK) {
            pages = pr_job_pages(j);
            rc = io_flush(&io);
        }
        pr_job_end(j);
    }
    if (f >= 0) {
        rc2 = path != NULL ? os_close_sync(f) : os_spool_close(f);
        if (rc == GE_OK)
            rc = rc2;
        if (rc != GE_OK && path != NULL)
            os_remove(path);
    }
    mem_pfree(buf);
    ca_pages_end(p);
    mem_pfree(p);
    ca_doc_name(d, name, sizeof name);
    if (rc == GE_OK && path != NULL)
        tui_status_msgf(tui_str(STR_CA_EXPORTED), os_path_base(path),
                        (unsigned)pages);
    else if (rc == GE_OK)
        tui_status_msgf(tui_str(STR_CA_PRINTED), name, (unsigned)pages);
    else if (rc == GE_CANCEL)
        tui_status_msg(tui_str(STR_CA_CANCELLED));
    else
        ca_error(path != NULL ? STR_CA_CANNOT_EXPORT : STR_CA_CANNOT_PRINT,
                 path != NULL ? os_path_base(path) : name, rc);
    return rc;
}

/* A CSV or TSV file of one sheet. */
int ca_write_sheet(CaBook *b, u8 sheet, const FmRange *r, const char *path,
                   int fmt, int all)
{
    OsFile f;
    IoWr io;
    u8 *buf = mem_palloc(OUT_BUF);
    int rc, rc2;

    if (buf == NULL)
        return GE_NOMEM;
    f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);
    if (f < 0) {
        mem_pfree(buf);
        return f;
    }
    io_wr_file(&io, f, buf, OUT_BUF);
#ifndef GUS_DOS
    if (fmt > CF_TSV)
        rc = ca_other_save(b, sheet, r, &io, fmt);
    else
#endif
    rc = ca_csv_save(b, sheet, r, &io, fmt == CF_TSV ? '\t' : ',',
                     (os_names_83() ? CA_CSV_CRLF : 0) |
                     (all ? 0 : CA_CSV_SHOWN));
    if (rc == GE_OK)
        rc = io_flush(&io);
    rc2 = os_close_sync(f);
    if (rc == GE_OK)
        rc = rc2;
    if (rc != GE_OK)
        os_remove(path);
    mem_pfree(buf);
    return rc;
}

static int export_to(CaWin *w, const char *path, int fmt, int all)
{
    int rc;

    if (fmt >= CF_PS)
        return ca_print(w->d, w->sheet, NULL, 0, path, fmt, NULL, 1);
    rc = ca_calculate(w->d->b);
    if (rc == GE_OK)
        rc = ca_write_sheet(w->d->b, w->sheet, NULL, path, fmt, all);
    if (rc != GE_OK)
        ca_error(STR_CA_CANNOT_EXPORT, os_path_base(path), rc);
    else
        tui_status_msgf(tui_str(STR_CA_SAVED), os_path_base(path));
    return rc;
}

int ca_export(CaWin *w, const char *path)
{
    char *const buf = ca_room->export_path;
    static int last = ID_CA_X_CSV;
    const char *topic;
    TuiDlg *d;
    int id, fmt, rc, all;

    if (path != NULL) {         /* from a macro: the extension decides */
        fmt = ca_format_of(path);
        rc = os_path_abs(buf, GUS_PATH_MAX, path);
        if (fmt == CF_GC || fmt == CF_SC)       /* Save As writes these */
            rc = GE_UNSUPPORTED;
        if (rc != GE_OK) {
            ca_error(STR_CA_CANNOT_EXPORT, os_path_base(path), rc);
            return rc;
        }
        return export_to(w, buf, fmt, 0);
    }
    d = tui_dlg_create(DLG_CA_EXPORT, NULL, NULL);
    if (d == NULL) {
        ca_error(STR_CA_CANNOT_EXPORT, "", GE_NOMEM);
        return GE_NOMEM;
    }
    tui_dlg_set_radio(d, last);
    topic = tui_help_context("calc.export");
    id = tui_dlg_run(d);
    if (id == IDOK)
        last = tui_dlg_get_radio(d, ID_CA_X_CSV);
    all = tui_dlg_get_check(d, ID_CA_X_HIDDEN);
    tui_dlg_free(d);
    fmt = last == ID_CA_X_CSV ? CF_CSV : last == ID_CA_X_TSV ? CF_TSV
        : last == ID_CA_X_WK1 ? CF_WK1 : last == ID_CA_X_SLK ? CF_SLK
        : last == ID_CA_X_DBF ? CF_DBF
        : last == ID_CA_X_PDF ? CF_PDF : last == ID_CA_X_PS ? CF_PS
        : last == ID_CA_X_PCL ? CF_PCL : CF_TEXT;
    if (id == IDOK) {
        ca_doc_path_for(w->d, buf, GUS_PATH_MAX, ca_format_ext(fmt));
        id = tui_file_dialog(tui_str(STR_CA_EXPORT), buf, GUS_PATH_MAX,
                             ca_format_ext(fmt), TUI_FD_SAVE);
    }
    tui_help_context(topic);
    return id == IDOK ? export_to(w, buf, fmt, all) : GE_CANCEL;
}
