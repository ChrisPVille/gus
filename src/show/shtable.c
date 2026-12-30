/* shtable.c -- the object "table" on a slide (SH-9, not on DOS): cells of a
 * workbook, "@object table file=sales.gc sheet=May range=A1:C5"
 * (docs/formats/gs.md), and the dialog for it. The workbook is read as the
 * linked tables of Write read it (wrlinkc.c); what it gives is kept until its
 * file changes. */
#include "sh_int.h"
#include "guschart.h"
#include "gusres.h"
#include <string.h>

#define TYPE "table"
#define COLS SH_CELL_COLS
#define ROWS 60
#define CELL 100                /* bytes of a cell */
#define KEEP 4                  /* tables */
#define TEXT_MAX 16000U

typedef struct Words {
    char file[GUS_PATH_MAX];
    char sheet[40], range[80];
    u8 heads;                   /* the first row is a heading */
} Words;

typedef struct Kept {
    struct Kept *next;          /* the last one used is the first */
    char *path;                 /* of the workbook; behind it the words */
    const char *words;
    u32 size, mtime;
    u16 rows, cols;
    u8 heads;
    u8 wide[COLS];              /* characters of the longest cell */
    char *text;                 /* the cells by rows, each with its end */
} Kept;

static Kept *kept;

/* ================= the workbook ================= */

/* What the words say; others are left alone. */
static int read_words(Words *k, const char *s)
{
    char key[16], *val = (char *)mem_palloc(SH_OBJ_TEXT);
    int rc = GE_NOMEM;

    memset(k, 0, sizeof *k);
    k->heads = 1;
    while (val != NULL &&
           (rc = ch_next(&s, key, sizeof key, val, SH_OBJ_TEXT)) == 1) {
        if (strcmp(key, "file") == 0)
            gus_strlcpy(k->file, val, sizeof k->file);
        else if (strcmp(key, "sheet") == 0)
            gus_strlcpy(k->sheet, val, sizeof k->sheet);
        else if (strcmp(key, "range") == 0)
            gus_strlcpy(k->range, val, sizeof k->range);
        else if (strcmp(key, "heads") == 0)
            k->heads = (u8)(strcmp(val, "no") != 0);
    }
    mem_pfree(val);
    return rc;
}

static void kept_free(Kept *k)
{
    mem_pfree(k->path);
    mem_pfree(k->text);
    mem_pfree(k);
}

/* Reads the cells. */
static int take(Kept *k, const Words *w, const char *path)
{
    char *all = (char *)mem_palloc(TEXT_MAX);
    WrCells *c = NULL;
    u16 i, j, n, used = 0;
    int rc = all != NULL ? wr_cells_open(&c, path) : GE_NOMEM;

    if (rc == GE_OK)
        rc = wr_cells_range(c, w->sheet, w->range, &k->rows, &k->cols);
    if (rc == GE_OK && (k->rows > ROWS || k->cols > COLS))
        rc = GE_TOOBIG;
    for (i = 0; rc == GE_OK && i < k->rows; i++)
        for (j = 0; rc == GE_OK && j < k->cols; j++) {
            if (used > TEXT_MAX - CELL) {
                rc = GE_TOOBIG;
                break;
            }
            wr_cells_text(c, i, j, all + used, CELL);
            n = (u16)strlen(all + used);
            k->wide[j] = (u8)GUS_MAX(k->wide[j], n);
            used = (u16)(used + n + 1);
        }
    wr_cells_close(c);
    if (rc == GE_OK) {
        k->text = (char *)mem_palloc(used);
        if (k->text != NULL)
            memcpy(k->text, all, used);
        else
            rc = GE_NOMEM;
    }
    mem_pfree(all);
    k->heads = (u8)(w->heads && k->rows > 1);
    return rc;
}

static Kept *kept_new(const char *path, const char *words, const OsStat *st)
{
    const u16 n = (u16)(strlen(path) + 1);
    Kept *k = (Kept *)mem_pcalloc(sizeof *k);

    if (k == NULL)
        return NULL;
    k->path = (char *)mem_palloc((u16)(n + strlen(words) + 1));
    if (k->path == NULL) {
        mem_pfree(k);
        return NULL;
    }
    strcpy(k->path, path);
    strcpy(k->path + n, words);
    k->words = k->path + n;
    k->size = st->size;
    k->mtime = st->mtime;
    return k;
}

/* The table of an object, as the file was saved last. */
static int table_of(Kept **out, const ShObject *ob)
{
    char path[GUS_PATH_MAX];
    Words *w = (Words *)mem_palloc(sizeof *w);
    Kept *k = NULL, **p;
    OsStat st;
    u16 n;
    int rc = w != NULL ? read_words(w, ob->args) : GE_NOMEM;

    if (rc == GE_OK)
        rc = w->file[0] && w->range[0]
            ? wr_rel_path(path, sizeof path, ob->deck, w->file) : GE_FORMAT;
    if (rc == GE_OK)
        rc = os_stat(path, &st);
    for (p = &kept, n = 1; rc == GE_OK && (k = *p) != NULL; p = &k->next, n++)
        if (strcmp(k->path, path) == 0 && strcmp(k->words, ob->args) == 0) {
            *p = k->next;
            if (k->size == st.size && k->mtime == st.mtime)
                break;
            kept_free(k);
            k = NULL;
            break;
        } else if (n == KEEP) {         /* the one not used for longest */
            *p = NULL;
            kept_free(k);
            k = NULL;
            break;
        }
    if (rc == GE_OK && k == NULL) {
        k = kept_new(path, ob->args, &st);
        rc = k != NULL ? take(k, w, path) : GE_NOMEM;
        if (rc != GE_OK && k != NULL)
            kept_free(k);
    }
    mem_pfree(w);
    if (rc != GE_OK)
        return rc;
    k->next = kept;
    kept = *out = k;
    return GE_OK;
}

static void refresh(void)
{
    Kept *k;

    while ((k = kept) != NULL) {
        kept = k->next;
        kept_free(k);
    }
}

/* ================= drawing ================= */

/* Numbers stand at the right. */
static int is_number(const char *s)
{
    int digits = 0;

    for (; *s; s++)
        if (gus_isdigit((u8)*s))
            digits = 1;
        else if ((u8)*s >= 128 || strchr(" .,+-%$()", *s) == NULL)
            return 0;
    return digits;
}

/* The widest columns give way until all have room, with two cells between. */
static void fit(const Kept *k, u8 *col, int room)
{
    u16 i, at;
    int all = -2 - room;

    for (i = 0; i < k->cols; i++) {
        col[i] = GUS_MAX(k->wide[i], 1);
        all += col[i] + 2;
    }
    for (; all > 0; all--) {
        for (at = 0, i = 1; i < k->cols; i++)
            if (col[i] > col[at])
                at = i;
        if (col[at] <= 1)
            break;
        col[at]--;
    }
}

static int cells(const ShObject *ob, ShCanvas *c, int x, int y, int w, int h)
{
    Kept *k;
    const char *s;
    u8 col[COLS], look;
    u16 i, j;
    int at, n, all, end = y + h, rc = table_of(&k, ob);

    if (rc != GE_OK)
        return rc;
    fit(k, col, w);
    for (all = -2, j = 0; j < k->cols; j++)
        all += col[j] + 2;
    for (s = k->text, i = 0; i < k->rows && y < end; i++, y++) {
        if (y == end - 1 && i + 1 < k->rows) {  /* there are more */
            sh_put(c, x, y, SG_ELLIPSIS, SHL_DIM);
            break;
        }
        look = (u8)(i == 0 && k->heads ? SHL_BOLD : 0);
        for (at = x, j = 0; j < k->cols; at += col[j++] + 2, s += n + 1) {
            n = (int)strlen(s);
            if (at + col[j] > x + w)
                continue;
            if (n > col[j]) {
                sh_putn(c, at, y, (const u8 *)s, col[j] - 1, look);
                sh_put(c, at + col[j] - 1, y, SG_ELLIPSIS, SHL_DIM);
            } else {
                sh_putn(c, is_number(s) ? at + col[j] - n : at, y,
                        (const u8 *)s, n, look);
            }
        }
        if (look && y + 1 < end)
            for (y++, n = 0; n < GUS_MIN(all, w); n++)
                sh_put(c, x + n, y, SG_HLINE, SHL_MARK);
    }
    return GE_OK;
}

#define LARGE PR_PT(18)
#define SMALL PR_PT(6)
#define GAP(size) (size)        /* between columns */
#define LEAD(size) ((size) * 13 / 10)

static int font_of(const Kept *k, u16 row)
{
    return row == 0 && k->heads ? PR_HELV + PR_F_BOLD : PR_HELV;
}

/* Widths of the columns in a size; returns that of the table. */
static PrLen measure(const Kept *k, PrLen size, PrLen *col)
{
    const char *s = k->text;
    PrLen w, all = -GAP(size);
    u16 i, j;

    memset(col, 0, COLS * sizeof *col);
    for (i = 0; i < k->rows; i++)
        for (j = 0; j < k->cols; j++, s += strlen(s) + 1) {
            w = pr_text_width(font_of(k, i), size, (const u8 *)s,
                              (u16)strlen(s));
            col[j] = GUS_MAX(col[j], w);
        }
    for (j = 0; j < k->cols; j++)
        all += col[j] + GAP(size);
    return all;
}

static int print(const ShObject *ob, PrOut *o, PrLen x, PrLen y, PrLen w,
                 PrLen h)
{
    Kept *k;
    PrLen col[COLS], size = LARGE, all, at, tw;
    const char *s;
    u16 i, j, n;
    int rc = table_of(&k, ob);

    if (rc != GE_OK)
        return rc;
    /* As large as there is room for all of it. */
    while (LEAD(size) * k->rows + size / 2 > h && size > SMALL)
        size -= PR_PT(1);
    while ((all = measure(k, size, col)) > w && size > SMALL)
        size -= PR_PT(1);
    if (all > w || LEAD(size) * k->rows + size / 2 > h)
        return GE_TOOBIG;       /* nothing is left out in silence */
    for (s = k->text, i = 0; rc == GE_OK && i < k->rows; i++) {
        y += LEAD(size);
        for (at = x, j = 0; rc == GE_OK && j < k->cols; j++, s += n + 1) {
            n = (u16)strlen(s);
            tw = is_number(s) ? col[j] - pr_text_width(font_of(k, i), size,
                                                       (const u8 *)s, n) : 0;
            if (n > 0)
                rc = o->drv->text(o, at + tw, y, font_of(k, i), size,
                                  (const u8 *)s, n);
            at += col[j] + GAP(size);
        }
        if (rc == GE_OK && i == 0 && k->heads) {
            y += size / 2;
            rc = o->drv->rule(o, x, y, x + all, y, 500L);
        }
    }
    return rc;
}

/* A line for each row, as the rows of other tables are told. */
static int text(const ShObject *ob, char *buf, u16 size)
{
    Kept *k;
    const char *s;
    u16 i, j;
    int rc = table_of(&k, ob);

    if (rc != GE_OK)
        return rc;
    buf[0] = 0;
    for (s = k->text, i = 0; i < k->rows; i++)
        for (j = 0; j < k->cols; j++, s += strlen(s) + 1) {
            if (i + j > 0)
                gus_strlcat(buf, j > 0 ? "; " : "\n", size);
            gus_strlcat(buf, s, size);
        }
    return GE_OK;
}

const ShObjType sh_table_type = { TYPE, cells, print, refresh, text };

/* ================= the dialog ================= */

typedef struct Ask {
    char old[SH_OBJ_TEXT];      /* the words behind the type */
    char now[SH_OBJ_TEXT];      /* the new paragraph */
    char val[SH_OBJ_TEXT];
    const char *deck;
    Words w;
} Ask;

static int refuse(TuiDlg *d, const char *msg, u16 id)
{
    tui_msgbox(tui_str(STR_SH_TABLE), msg, TUI_MB_OK);
    tui_dlg_focus(d, id);
    return 0;
}

/* Whether there is such a table; says what is wrong. */
static int possible(TuiDlg *d, const Ask *a)
{
    char path[GUS_PATH_MAX];
    WrCells *c = NULL;
    u16 rows = 0, cols = 0;
    int rc;

    if (a->w.file[0] == 0)
        return refuse(d, tui_str(STR_SH_TB_FILE), ID_SH_TB_FILE);
    rc = wr_rel_path(path, sizeof path, a->deck, a->w.file);
    if (rc == GE_OK)
        rc = wr_cells_open(&c, path);
    if (rc != GE_OK)
        return refuse(d, wr_reason(rc), ID_SH_TB_FILE);
    rc = wr_cells_range(c, a->w.sheet, a->w.range, &rows, &cols);
    wr_cells_close(c);
    if (rc != GE_OK)
        return refuse(d, tui_str(STR_SH_TB_RANGE), ID_SH_TB_RANGE);
    if (rows > ROWS || cols > COLS)
        return refuse(d, tui_str(STR_SH_TB_LARGE), ID_SH_TB_RANGE);
    return 1;
}

/* Makes the paragraph; words the dialog does not have stay behind its own. */
static int make(Ask *a)
{
    const u16 size = sizeof a->now;
    const char *s = a->old;
    char key[16];
    int rc;

    strcpy(a->now, TYPE);
    rc = ch_put(a->now, size, "file", a->w.file);
    if (rc == GE_OK && a->w.sheet[0])
        rc = ch_put(a->now, size, "sheet", a->w.sheet);
    if (rc == GE_OK)
        rc = ch_put(a->now, size, "range", a->w.range);
    if (rc == GE_OK && !a->w.heads)
        rc = ch_put(a->now, size, "heads", "no");
    while (rc == GE_OK &&
           ch_next(&s, key, sizeof key, a->val, sizeof a->val) == 1)
        if (strcmp(key, "file") != 0 && strcmp(key, "sheet") != 0 &&
            strcmp(key, "range") != 0 && strcmp(key, "heads") != 0)
            rc = ch_put(a->now, size, key, a->val);
    return rc;
}

static int proc(TuiDlg *d, int msg, int id, void *ctx)
{
    Ask *a = (Ask *)ctx;

    if (msg != TUI_DM_BUTTON || id != IDOK)
        return 0;
    tui_dlg_get_text(d, ID_SH_TB_FILE, a->w.file, sizeof a->w.file);
    tui_dlg_get_text(d, ID_SH_TB_SHEET, a->w.sheet, sizeof a->w.sheet);
    tui_dlg_get_text(d, ID_SH_TB_RANGE, a->w.range, sizeof a->w.range);
    a->w.heads = (u8)tui_dlg_get_check(d, ID_SH_TB_HEADS);
    if (!possible(d, a))
        return 1;               /* it stays open */
    return make(a) != GE_OK &&
           !refuse(d, tui_str(STR_SH_CH_LONG), ID_SH_TB_FILE);
}

static int ask(Ask *a)
{
    TuiDlg *d = tui_dlg_create(DLG_SH_TABLE, proc, a);
    const char *topic;
    int id;

    if (d == NULL)
        return GE_NOMEM;
    tui_dlg_set_text(d, ID_SH_TB_FILE, a->w.file);
    tui_dlg_set_text(d, ID_SH_TB_SHEET, a->w.sheet);
    tui_dlg_set_text(d, ID_SH_TB_RANGE, a->w.range);
    tui_dlg_set_check(d, ID_SH_TB_HEADS, a->w.heads);
    topic = tui_help_context("show.tables");
    id = tui_dlg_run(d);
    tui_help_context(topic);
    tui_dlg_free(d);
    return id == IDOK ? GE_OK : GE_CANCEL;
}

int sh_table(ShWin *w)
{
    ShSlide s;
    ShPara p;
    Ask *a;
    int rc, there;

    if (!wr_can_edit(&w->w))
        return GE_PERM;
    a = (Ask *)mem_palloc(sizeof *a);
    if (a == NULL) {
        tui_error(tui_str(STR_WR_CANNOT_ASK), GE_NOMEM);
        return GE_NOMEM;
    }
    a->deck = doc_path(w->w.d->doc);
    sh_slide(sh_deck(w), sh_current(w), &s);
    there = sh_obj_find(w, &s, TYPE, &p, a->old);
    if (!there)
        a->old[0] = 0;
    rc = read_words(&a->w, a->old);
    if (rc < 0 && rc != GE_NOMEM) {
        tui_msgbox(tui_str(STR_SH_TABLE), tui_str(STR_SH_CH_BAD), TUI_MB_OK);
        mem_pfree(a);
        return GE_FORMAT;
    }
    if (rc == GE_OK)
        rc = ask(a);
    if (rc == GE_NOMEM)
        tui_error(tui_str(STR_WR_CANNOT_ASK), rc);
    if (rc == GE_OK)
        rc = sh_obj_put(w, &s, there, &p, a->now);
    mem_pfree(a);
    return rc;
}
