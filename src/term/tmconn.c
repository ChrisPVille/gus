/* tmconn.c -- the user's connections: their file, their list, their form. */
#include "term_int.h"
#include "gusres.h"
#include <string.h>

#define FILE_NAME "term.ini"

static const u32 speeds[] = {
    300, 600, 1200, 2400, 4800, 9600, 19200, 38400UL, 57600UL, 115200UL
};
/* Resident on DOS, so short: bits, parity, stop. */
static const char forms[][4] = { "8N1", "7E1", "7O1", "8E1", "8O1", "8N2" };
static const char flows[][5] = { "none", "xon", "rts", "both" };

void tm_conn_default(TmConn *c)
{
    memset(c, 0, sizeof *c);
    c->set.baud = 9600;
    c->set.bits = 8;
    c->set.parity = 'N';
    c->set.stop = 1;
    c->set.flow = OS_SER_XON;
    c->back = 127;
}

static void form_text(const OsSerSet *s, char *buf)
{
    buf[0] = (char)('0' + s->bits);
    buf[1] = (char)s->parity;
    buf[2] = (char)('0' + s->stop);
    buf[3] = 0;
}

static void form_set(OsSerSet *s, const char *f)
{
    if (strlen(f) < 3)
        return;
    s->bits = (u8)(f[0] == '7' ? 7 : 8);
    s->parity = (u8)(f[1] == 'E' || f[1] == 'O' ? f[1] : 'N');
    s->stop = (u8)(f[2] == '2' ? 2 : 1);
}

void tm_conn_text(const TmConn *c, char *buf, u16 size)
{
    char form[4];

    if (c->line[0] == '!') {
        gus_strlcpy(buf, c->line + 1, size);
        return;
    }
    form_text(&c->set, form);
    gus_fmt(buf, size, "%lu %s", (unsigned long)c->set.baud, form);
}

/* ================= the file ================= */

static void take_value(TmConn *c, const char *key, const char *v)
{
    i32 n = 0;
    u16 i;

    gus_atoi(v, &n);
    if (strcmp(key, "line") == 0)
        gus_strlcpy(c->line, v, sizeof c->line);
    else if (strcmp(key, "phone") == 0)
        gus_strlcpy(c->phone, v, sizeof c->phone);
    else if (strcmp(key, "init") == 0)
        gus_strlcpy(c->init, v, sizeof c->init);
    else if (strcmp(key, "speed") == 0 && n >= 300)
        c->set.baud = (u32)n;
    else if (strcmp(key, "form") == 0)
        form_set(&c->set, v);
    else if (strcmp(key, "back") == 0)
        c->back = (u8)(n == 8 ? 8 : 127);
    else if (strcmp(key, "echo") == 0)
        c->echo = (u8)(n != 0);
    else if (strcmp(key, "modem") == 0)
        c->modem = (u8)(n != 0);
    else if (strcmp(key, "flow") == 0)
        for (i = 0; i < GUS_COUNT(flows); i++)
            if (strcmp(v, flows[i]) == 0)
                c->set.flow = (u8)i;
}

static void read_list(TmList *l, OsFile f)
{
    char line[128], *eq;
    TmConn *c = NULL;
    u8 buf[128];
    IoRd r;
    int more;
    i16 n;

    io_rd_file(&r, f, buf, sizeof buf);
    while ((n = io_get_line(&r, line, sizeof line, &more)) >= 0 ||
           n == GE_TOOBIG) {
        eq = strchr(line, '=');
        if (line[0] == '[' && l->n < TM_CONNS) {
            c = &l->c[l->n++];
            tm_conn_default(c);
            gus_strlcpy(c->name, line + 1, sizeof c->name);
            eq = strchr(c->name, ']');
            if (eq != NULL)
                *eq = 0;
        } else if (line[0] == '[') {
            c = NULL;
        } else if (c != NULL && eq != NULL) {
            *eq = 0;
            take_value(c, line, eq + 1);
        }
    }
}

/* A line, a modem, and on Unix this machine. */
static void usual(TmList *l)
{
    const int dos = os_names_83();
    TmConn *c = l->c;

    tm_conn_default(c);
    gus_strlcpy(c->name, tui_str(STR_TM_LINE), sizeof c->name);
    gus_strlcpy(c->line, dos ? "COM1" : "/dev/tty01", sizeof c->line);
    c++;
    tm_conn_default(c);
    gus_strlcpy(c->name, tui_str(STR_TM_MODEM), sizeof c->name);
    gus_strlcpy(c->line, dos ? "COM2" : "/dev/tty02", sizeof c->line);
    c->set.flow = OS_SER_RTS;
    c->modem = 1;
    gus_strlcpy(c->init, "ATZ", sizeof c->init);
    l->n = 2;
    if (!dos) {
        c++;
        tm_conn_default(c);
        gus_strlcpy(c->name, tui_str(STR_TM_SHELL), sizeof c->name);
        gus_strlcpy(c->line, "!", sizeof c->line);
        l->n = 3;
    }
}

TmList *tm_list_load(void)
{
    TmList *l = (TmList *)mem_pcalloc(sizeof *l);
    char path[GUS_PATH_MAX];
    OsFile f;

    if (l == NULL)
        return NULL;
    f = app_config_path(path, sizeof path, FILE_NAME) == GE_OK
        ? os_open(path, OS_RD) : GE_NOTFOUND;
    if (f < 0) {
        usual(l);
        return l;
    }
    read_list(l, f);
    os_close(f);
    return l;
}

int tm_list_save(const TmList *l)
{
    int r, i;
    AppSave *s = app_save_begin(FILE_NAME, &r);
    const TmConn *c = l->c;
    char form[4];

    if (s == NULL)
        return r;
    for (i = 0; i < (int)l->n; i++, c++) {
        form_text(&c->set, form);
        io_printf(&s->w, "[%s]\nline=%s\nspeed=%lu\nform=%s\nflow=%s\n",
                  c->name, c->line, (unsigned long)c->set.baud, form,
                  flows[c->set.flow & 3]);
        io_printf(&s->w, "back=%d\necho=%d\nmodem=%d\nphone=%s\ninit=%s\n",
                  c->back, c->echo, c->modem, c->phone, c->init);
    }
    return app_save_end(s);
}

int (*tm_line_there)(const char *line) = NULL;

/* 1 if the device exists. On DOS only opening a port tells that. */
static int is_there(const TmConn *c)
{
    OsStat st;

    if (c->line[0] == '!')
        return 1;
    if (tm_line_there != NULL)
        return tm_line_there(c->line);
    return os_names_83() || os_stat(c->line, &st) == GE_OK;
}

int tm_find(const char *name, TmConn *c)
{
    TmList *l = tm_list_load();
    int i, r = GE_NOTFOUND;

    if (l == NULL)
        return GE_NOMEM;
    for (i = 0; i < (int)l->n && r != GE_OK; i++)
        if (name != NULL ? gus_stricmp(name, l->c[i].name) == 0
                         : l->c[i].modem && is_there(&l->c[i])) {
            *c = l->c[i];
            r = GE_OK;
        }
    /* No modem has its line here: the first one, for what there is to say. */
    for (i = 0; name == NULL && i < (int)l->n && r != GE_OK; i++)
        if (l->c[i].modem) {
            *c = l->c[i];
            r = GE_OK;
        }
    mem_pfree(l);
    return r;
}

/* ================= the form ================= */

static void speed_row(void *ctx, u16 row, char *buf, u16 size)
{
    (void)ctx;
    gus_fmt(buf, size, "%lu", (unsigned long)speeds[row]);
}

static void form_row(void *ctx, u16 row, char *buf, u16 size)
{
    (void)ctx;
    gus_strlcpy(buf, forms[row], size);
}

static void flow_row(void *ctx, u16 row, char *buf, u16 size)
{
    (void)ctx;
    gus_strlcpy(buf, tui_str((u16)(STR_TM_FLOW0 + row)), size);
}

static int edit_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    const TmConn *c = (const TmConn *)ctx;
    char buf[64];
    u16 i, sel = 0;

    if (msg == TUI_DM_INIT) {
        tui_dlg_set_text(d, ID_TM_NAME, c->name);
        tui_dlg_set_text(d, ID_TM_LINE, c->line);
        tui_dlg_set_text(d, ID_TM_PHONE, c->phone);
        tui_dlg_set_text(d, ID_TM_INIT, c->init);
        tui_dlg_set_check(d, ID_TM_ECHO, c->echo);
        tui_dlg_set_check(d, ID_TM_BS, c->back == 8);
        tui_dlg_set_check(d, ID_TM_ISMODEM, c->modem);
        tui_dlg_list(d, ID_TM_SPEED, GUS_COUNT(speeds), speed_row, NULL);
        for (i = 0; i < GUS_COUNT(speeds); i++)
            if (speeds[i] == c->set.baud)
                sel = i;
        tui_dlg_set_sel(d, ID_TM_SPEED, sel);
        tui_dlg_list(d, ID_TM_FORM, GUS_COUNT(forms), form_row, NULL);
        form_text(&c->set, buf);
        for (i = 0, sel = 0; i < GUS_COUNT(forms); i++)
            if (strcmp(forms[i], buf) == 0)
                sel = i;
        tui_dlg_set_sel(d, ID_TM_FORM, sel);
        tui_dlg_list(d, ID_TM_FLOW, 4, flow_row, NULL);
        tui_dlg_set_sel(d, ID_TM_FLOW, c->set.flow & 3);
        return 0;
    }
    if (msg != TUI_DM_BUTTON || id != IDOK)
        return 0;
    tui_dlg_get_text(d, ID_TM_NAME, buf, sizeof buf);
    if (buf[0] == 0 || strchr(buf, ']') != NULL) {
        tui_msgbox(tui_str(STR_TM_TITLE), tui_str(STR_TM_NO_NAME), TUI_MB_OK);
        tui_dlg_focus(d, ID_TM_NAME);
        return 1;
    }
    tui_dlg_get_text(d, ID_TM_LINE, buf, sizeof buf);
    if (buf[0] == 0 || (buf[0] == '!' && os_names_83())) {
        tui_msgbox(tui_str(STR_TM_TITLE), tui_str(STR_TM_NO_LINE), TUI_MB_OK);
        tui_dlg_focus(d, ID_TM_LINE);
        return 1;
    }
    return 0;
}

/* 1 if the user has filled it in. */
static int edit(TmConn *c)
{
    TuiDlg *d = tui_dlg_create(DLG_TM_CONN, edit_proc, c);
    int ok;

    if (d == NULL)
        return 0;
    ok = tui_dlg_run(d) == IDOK;
    if (ok) {
        tui_dlg_get_text(d, ID_TM_NAME, c->name, sizeof c->name);
        tui_dlg_get_text(d, ID_TM_LINE, c->line, sizeof c->line);
        tui_dlg_get_text(d, ID_TM_PHONE, c->phone, sizeof c->phone);
        tui_dlg_get_text(d, ID_TM_INIT, c->init, sizeof c->init);
        c->echo = (u8)tui_dlg_get_check(d, ID_TM_ECHO);
        c->back = (u8)(tui_dlg_get_check(d, ID_TM_BS) ? 8 : 127);
        c->modem = (u8)tui_dlg_get_check(d, ID_TM_ISMODEM);
        c->set.baud = speeds[tui_dlg_get_sel(d, ID_TM_SPEED)];
        form_set(&c->set, forms[tui_dlg_get_sel(d, ID_TM_FORM)]);
        c->set.flow = (u8)tui_dlg_get_sel(d, ID_TM_FLOW);
    }
    tui_dlg_free(d);
    return ok;
}

/* ================= the list ================= */

/* What the dialog shows of the file's list: first what runs on this machine,
 * then the lines that there are. The others stay in the file. */
typedef struct View {
    TmList *l;
    u8 n;
    u8 at[TM_CONNS];            /* places in the list */
    i16 added;                  /* made here: shown in any case; -1 */
} View;

/* Chooses the rows; returns the one of entry `want`. */
static u16 look(View *v, int want)
{
    int own, i;
    u16 row = 0;

    v->n = 0;
    for (own = 1; own >= 0; own--)
        for (i = 0; i < (int)v->l->n; i++)
            if ((v->l->c[i].line[0] == '!') == own &&
                (i == v->added || is_there(&v->l->c[i]))) {
                if (i == want)
                    row = v->n;
                v->at[v->n++] = (u8)i;
            }
    return row;
}

static void list_row(void *ctx, u16 row, char *buf, u16 size)
{
    const View *v = (const View *)ctx;
    const TmConn *c = &v->l->c[v->at[row]];
    char what[40];

    tm_conn_text(c, what, sizeof what);
    gus_fmt(buf, size, "%-22s %-14s %s", c->name,
            c->line[0] == '!' ? "" : c->line, what);
}

/* Fills the dialog's list and selects an entry. */
static void fill(TuiDlg *d, View *v, int want)
{
    const u16 row = look(v, want);
    const int hidden = (int)v->l->n - v->n;
    char buf[80];

    tui_dlg_list(d, ID_TM_LIST, v->n, list_row, v);
    if (v->n > 0)
        tui_dlg_set_sel(d, ID_TM_LIST, row);
    buf[0] = 0;
    if (hidden > 0)
        gus_fmt(buf, sizeof buf, tui_str(hidden == 1 ? STR_TM_HIDDEN1
                                                : STR_TM_HIDDEN), (unsigned)hidden);
    tui_dlg_set_text(d, ID_TM_NOTE, buf);
}

static void changed(TuiDlg *d, View *v, int want)
{
    const int r = tm_list_save(v->l);

    if (r != GE_OK)
        tui_error(tui_str(STR_TM_KEEP), r);
    fill(d, v, want);
}

static int list_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    View *v = (View *)ctx;
    TmList *l = v->l;
    u16 row, sel;
    TmConn *c;

    if (msg == TUI_DM_INIT) {
        fill(d, v, -1);
        return 0;
    }
    if (msg == TUI_DM_ACTIVATE && v->n > 0)
        tui_dlg_end(d, IDOK);
    if (msg != TUI_DM_BUTTON)
        return 0;
    if (id == ID_TM_NEW && l->n < TM_CONNS) {
        c = &l->c[l->n];
        tm_conn_default(c);
        if (edit(c)) {
            v->added = (i16)l->n++;
            changed(d, v, v->added);
        }
        return 1;
    }
    if (v->n == 0)
        return id == IDOK || id == ID_TM_EDIT || id == ID_TM_DELETE ||
            id == ID_TM_NEW;
    row = tui_dlg_get_sel(d, ID_TM_LIST);
    sel = v->at[row];
    if (id == ID_TM_EDIT) {
        if (edit(&l->c[sel])) {
            v->added = (i16)sel;
            changed(d, v, sel);
        }
        return 1;
    }
    if (id == ID_TM_DELETE) {
        if (tui_msgboxf(tui_str(STR_TM_TITLE), TUI_MB_YESNO,
                        tui_str(STR_TM_DELETE), l->c[sel].name) == IDYES) {
            memmove(l->c + sel, l->c + sel + 1,
                    (u16)(l->n - 1 - sel) * sizeof *c);
            l->n--;
            if (v->added >= (i16)sel)
                v->added = (i16)(v->added == (i16)sel ? -1 : v->added - 1);
            changed(d, v, -1);
            if (v->n > 0)
                tui_dlg_set_sel(d, ID_TM_LIST, GUS_MIN(row, (u16)(v->n - 1)));
        }
        return 1;
    }
    return id == ID_TM_NEW;
}

int tm_choose(TmConn *c)
{
    TmList *l = tm_list_load();
    View v;
    TuiDlg *d = l != NULL ? tui_dlg_create(DLG_TM_LIST, list_proc, &v) : NULL;
    const char *topic;
    int ok = 0;

    if (d == NULL) {
        tui_error(tui_str(STR_TM_CONNECT), GE_NOMEM);
    } else {
        v.l = l;
        v.n = 0;
        v.added = -1;
        topic = tui_help_context("termconn");
        ok = tui_dlg_run(d) == IDOK && v.n > 0;
        tui_help_context(topic);
        if (ok)
            *c = l->c[v.at[tui_dlg_get_sel(d, ID_TM_LIST)]];
        tui_dlg_free(d);
    }
    mem_pfree(l);
    return ok;
}
