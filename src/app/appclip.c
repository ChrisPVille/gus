/* appclip.c -- the clipboard: clips in memory, forms, rendering, history.
 *
 * A clip is a run of bytes in pieces of CLIP_PIECE, its forms one behind the
 * other. Clips that are not in memory are in a file (appclipf.c); one that is
 * being written and gets too long goes on in its file. */
#include "gustui.h"
#include "clip_int.h"
#include <string.h>

ClipState *clip_st;
ClipConv clip_convs[CLIP_CONVS];

/* ================= the state ================= */

int clip_ready(void)
{
    if (clip_st == NULL) {
        clip_st = (ClipState *)mem_pcalloc(sizeof *clip_st);
        if (clip_st == NULL)
            return 0;
        clip_st->f = clip_st->rf = -1;
        clip_st->look = 1;
    }
    return 1;
}

int clip_index(int form)
{
    int k = 0;

    while (k < CLIP_FORMS - 1 && !(form & (1 << k)))
        k++;
    return k;
}

void clip_unload(Clip *c)
{
    int i;

    for (i = 0; i < CLIP_PIECES; i++) {
        mem_free(c->piece[i]);
        c->piece[i] = 0;
    }
    c->loaded = 0;
}

/* Clips held in memory take at most this many pieces together. */
static int pieces_allowed(void)
{
    return os_names_83() ? CLIP_PIECES / 2 : CLIP_PIECES * 2;
}

static int pieces_used(void)
{
    int i, k, n = 0;

    for (i = 0; i < clip_st->count; i++)
        for (k = 0; k < CLIP_PIECES; k++)
            n += clip_st->c[i].piece[k] != 0;
    return n;
}

/* Takes clip i out of the list. */
static void take_out(int i)
{
    clip_unload(&clip_st->c[i]);
    clip_file_shut();
    clip_st->count--;
    memmove(&clip_st->c[i], &clip_st->c[i + 1],
            (u16)((clip_st->count - i) * sizeof(Clip)));
}

/* Lets the oldest clip in memory but the newest `keep` go to its file. Returns
 * 0 if there was none. */
static int evict(int keep)
{
    int i;

    for (i = clip_st->count - 1; i >= keep; i--) {
        if (!clip_st->c[i].loaded)
            continue;
        if (!clip_st->c[i].saved && clip_file_save(i) != GE_OK) {
            if (i == 0)
                return 0;       /* rather no new one */
            take_out(i);
        } else {
            clip_unload(&clip_st->c[i]);
        }
        return 1;
    }
    return 0;
}

/* ================= adding bytes ================= */

/* The clip that app_clip_add() writes to: the new one, or clip 0. */
static Clip *target(void)
{
    return clip_st->fresh ? &clip_st->neu : &clip_st->c[0];
}

static int add_piece(Clip *c, int k)
{
    int keep = clip_st->fresh ? 0 : 1;

    do {
        c->piece[k] = mem_alloc(CLIP_PIECE);
    } while (c->piece[k] == 0 && evict(keep));
    return c->piece[k] != 0;
}

/* Bytes at the end of a clip in memory. GE_NOMEM: only a part is there. */
static int add_mem(Clip *c, const u8 *p, u16 n)
{
    u16 at, k, m;

    while (n > 0) {
        k = (u16)(c->size / CLIP_PIECE);
        at = (u16)(c->size % CLIP_PIECE);
        if (k >= CLIP_PIECES || (c->piece[k] == 0 && !add_piece(c, k)))
            return GE_NOMEM;
        m = (u16)GUS_MIN(n, CLIP_PIECE - at);
        memcpy((u8 *)mem_lock(c->piece[k]) + at, p, m);
        mem_unlock(c->piece[k]);
        c->size += m;
        c->len[clip_st->form] += m;
        p += m;
        n = (u16)(n - m);
    }
    return GE_OK;
}

static void add(const u8 *p, u16 n)
{
    Clip *c = target();
    u32 before = c->size;
    int rc = GE_NOMEM;

    if (c->size + n > CLIP_MAX) {
        clip_st->err = GE_TOOBIG;
        return;
    }
    if (c->loaded)
        rc = add_mem(c, p, n);
    if (rc == GE_NOMEM) {
        /* Too long for the memory: on in the file. */
        c->len[clip_st->form] -= c->size - before;
        c->size = before;
        rc = c->loaded ? clip_file_spill(c) : GE_OK;
        if (rc == GE_OK)
            rc = clip_file_add(c, p, n);
        if (rc == GE_OK) {
            c->size += n;
            c->len[clip_st->form] += n;
        }
    }
    clip_st->err = rc;
}

int app_clip_add(const void *p, u16 n)
{
    if (clip_st == NULL)
        return GE_NOMEM;
    if (clip_st->err == GE_OK && n > 0)
        add((const u8 *)p, n);
    return clip_st->err;
}

/* The bytes that follow are of this form. */
static void start_form(int k)
{
    Clip *c = target();

    clip_st->form = (u8)k;
    c->at[k] = c->size;
    c->len[k] = 0;
    c->forms |= (u8)(1 << k);
}

/* ================= the first line ================= */

/* Makes the line that the history shows. */
static void first_line(Clip *c)
{
    u8 buf[CLIP_FIRST];
    i16 n;
    u16 i, k = 0;

    n = clip_read(c, 0, 0, buf, sizeof buf);
    for (i = 0; n > 0 && i < (u16)n && k < CLIP_FIRST - 1; i++) {
        if (buf[i] == '\n' && k > 0)
            break;
        if (buf[i] > ' ' || (k > 0 && c->first[k - 1] != ' '))
            c->first[k++] = (char)(buf[i] > ' ' ? buf[i] : ' ');
    }
    c->first[k] = 0;
}

/* ================= offered clips ================= */

/* Has the current clip's forms in `want` rendered; one: only a piece. Returns
 * 1 if there is more. */
static int render(int want, int one)
{
    ClipState *s = clip_st;
    Clip *c = &s->c[0];
    int k, rc;

    while (s->offered & (want | s->doing)) {
        if (s->doing == 0) {
            for (k = 0; !(s->offered & want & (1 << k)); k++)
                ;
            s->doing = (u8)(1 << k);
            s->piece = 0;
            s->err = GE_OK;
            s->undo = c->size;
            clip_file_stop();
            start_form(k);
        }
        k = clip_index(s->doing);
        rc = s->render(s->ctx, s->doing, s->piece++);
        if (s->err != GE_OK)
            rc = s->err;
        if (rc == GE_BUSY) {
            if (one)
                return 1;
            continue;
        }
        if (rc != GE_OK) {
            c->forms &= (u8)~s->doing;
            c->len[k] = 0;
            c->size = s->undo;
        }
        s->offered &= (u8)~s->doing;
        s->doing = 0;
        c->saved = (u8)!c->loaded;
        s->dirty = 1;
        if (k == 0)
            first_line(c);
        if (one && s->offered)
            return 1;
    }
    if (s->offered == 0)
        clip_file_done(c);
    return 0;
}

void app_clip_settle(const void *ctx)
{
    if (clip_st != NULL && clip_st->offered &&
        (ctx == NULL || ctx == clip_st->ctx))
        (void)render(clip_st->offered, 0);
}

/* ================= copying ================= */

static void begin(const char *from)
{
    ClipState *s = clip_st;

    app_clip_settle(NULL);
    clip_file_stop();
    memset(&s->neu, 0, sizeof s->neu);
    gus_strlcpy(s->neu.from, from, sizeof s->neu.from);
    s->neu.loaded = 1;
    s->neu.time = os_time();
    s->fresh = 1;
    s->err = GE_OK;
}

/* Puts the new clip in front. */
static void put_in(void)
{
    ClipState *s = clip_st;

    s->fresh = 0;
    s->dirty = 1;
    if (s->count == CLIP_KEEP) {
        if (s->c[s->count - 1].saved)
            clip_file_remove(&s->c[s->count - 1]);
        take_out(s->count - 1);
    }
    memmove(&s->c[1], &s->c[0], (u16)(s->count * sizeof(Clip)));
    s->c[0] = s->neu;
    s->count++;
    /* Always later than the one before: the order goes by it. */
    if (s->count > 1 && s->c[0].time <= s->c[1].time)
        s->c[0].time = s->c[1].time + 1;
    s->c[0].serial = ++s->serial;
    while (pieces_used() > pieces_allowed() && evict(1))
        ;
}

int app_clip_begin(const char *from, int form)
{
    if (!clip_ready())
        return GE_NOMEM;
    (void)clip_look();
    begin(from);
    start_form(clip_index(form));
    return GE_OK;
}

int app_clip_form(int form)
{
    if (clip_st == NULL)
        return GE_NOMEM;
    if (clip_st->err == GE_OK)
        start_form(clip_index(form));
    return clip_st->err;
}

void app_clip_giveup(void)
{
    if (clip_st == NULL || !clip_st->fresh)
        return;
    clip_unload(&clip_st->neu);
    clip_file_drop(&clip_st->neu);
    clip_st->fresh = 0;
}

int app_clip_end(void)
{
    int rc;

    if (clip_st == NULL)
        return GE_NOMEM;
    rc = clip_st->err;
    if (rc == GE_OK)
        rc = clip_file_done(&clip_st->neu);
    if (rc != GE_OK) {
        app_clip_giveup();
        return rc;
    }
    put_in();
    first_line(&clip_st->c[0]);
    return GE_OK;
}

int app_clip_put_text(const char *from, const void *text, u16 n)
{
    int rc = app_clip_begin(from, CLIP_TEXT);

    if (rc != GE_OK)
        return rc;
    (void)app_clip_add(text, n);
    return app_clip_end();
}

u32 app_clip_offer(const char *from, int forms, AppClipRender fn, void *ctx)
{
    ClipState *s;

    if (!clip_ready())
        return 0;
    s = clip_st;
    (void)clip_look();
    begin(from);
    put_in();
    s->offered = (u8)forms;
    s->doing = 0;
    s->render = fn;
    s->ctx = ctx;
    return s->serial;
}

/* ================= pasting ================= */

u32 app_clip_serial(void)
{
    if (!clip_ready())
        return 0;
    (void)clip_look();
    return clip_st->count ? clip_st->c[0].serial : 0;
}

int app_clip_conv_add(int from, int to, AppClipConv fn)
{
    int i;

    for (i = 0; i < CLIP_CONVS && clip_convs[i].fn != NULL; i++)
        if (clip_convs[i].fn == fn && clip_convs[i].to == to)
            return GE_OK;
    if (i == CLIP_CONVS)
        return GE_TOOBIG;
    clip_convs[i].from = (u8)from;
    clip_convs[i].to = (u8)to;
    clip_convs[i].fn = fn;
    return GE_OK;
}

int app_clip_can(int form)
{
    int i, have;

    if (!clip_ready())
        return 0;
    if (clip_st->look)
        (void)clip_look();
    if (clip_st->count == 0)
        return 0;
    have = clip_st->c[0].forms | clip_st->offered;
    if (have & form)
        return 1;
    for (i = 0; i < CLIP_CONVS && clip_convs[i].fn != NULL; i++)
        if (clip_convs[i].to == form && (clip_convs[i].from & have))
            return 1;
    return (form == CLIP_TEXT && (have & (CLIP_CELLS | CLIP_RECORDS))) ||
           (form == CLIP_RICH && (have & CLIP_CELLS));
}

/* Runs a converter that adds a form to clip 0. */
static int convert(int from, int to, AppClipConv fn)
{
    Clip *c = &clip_st->c[0];
    int rc;

    (void)render(from, 0);
    if (!(c->forms & from))
        return GE_NOTFOUND;
    clip_file_stop();
    clip_st->undo = c->size;
    clip_st->err = GE_OK;
    start_form(clip_index(to));
    rc = fn();
    if (clip_st->err != GE_OK)
        rc = clip_st->err;
    if (rc != GE_OK) {
        c->forms &= (u8)~to;
        c->len[clip_index(to)] = 0;
        c->size = clip_st->undo;
    }
    c->saved = (u8)!c->loaded;
    clip_st->dirty = 1;
    if (clip_file_done(c) != GE_OK && rc == GE_OK)
        rc = GE_IO;
    return rc;
}

int app_clip_want(int form)
{
    Clip *c;
    int i, rc = GE_NOTFOUND;

    if (!clip_ready())
        return GE_NOMEM;
    (void)clip_look();
    if (clip_st->count == 0)
        return GE_NOTFOUND;
    c = &clip_st->c[0];
    (void)render(form, 0);
    if (c->forms & form)
        return GE_OK;
    for (i = 0; i < CLIP_CONVS && clip_convs[i].fn != NULL && rc != GE_OK; i++)
        if (clip_convs[i].to == form)
            rc = convert(clip_convs[i].from, form, clip_convs[i].fn);
    if (rc != GE_OK && form == CLIP_TEXT)
        rc = convert(CLIP_CELLS, form, clip_cells_text);
    if (rc != GE_OK && form == CLIP_TEXT)
        rc = convert(CLIP_RECORDS, form, clip_records_text);
    if (rc != GE_OK && form == CLIP_RICH) {
        (void)render(CLIP_TEXT, 0);     /* the cells as they look */
        rc = convert(CLIP_CELLS, form, clip_cells_rich);
    }
    if (rc == GE_OK && form == CLIP_TEXT)
        first_line(c);
    return rc;
}

u32 app_clip_len(int i, int form)
{
    if (clip_st == NULL || i < 0 || i >= clip_st->count ||
        !(clip_st->c[i].forms & form))
        return 0;
    return clip_st->c[i].len[clip_index(form)];
}

i16 clip_read(Clip *c, int k, u32 pos, void *buf, u16 n)
{
    u8 *to = (u8 *)buf;
    u16 at, m, left;
    MemH h;

    if (!(c->forms & (1 << k)) || pos >= c->len[k])
        return 0;
    n = (u16)GUS_MIN(n, GUS_MIN(c->len[k] - pos, 32000));
    pos += c->at[k];
    if (!c->loaded)
        return clip_file_read(c, pos, buf, n);
    for (left = n; left > 0; left = (u16)(left - m)) {
        h = c->piece[pos / CLIP_PIECE];
        at = (u16)(pos % CLIP_PIECE);
        m = (u16)GUS_MIN(left, CLIP_PIECE - at);
        memcpy(to, (u8 *)mem_lock(h) + at, m);
        mem_unlock(h);
        to += m;
        pos += m;
    }
    return (i16)n;
}

i16 app_clip_read(int i, int form, u32 pos, void *buf, u16 n)
{
    if (clip_st == NULL || i < 0 || i >= clip_st->count)
        return GE_RANGE;
    return clip_read(&clip_st->c[i], clip_index(form), pos, buf, n);
}

/* ================= history ================= */

int app_clip_count(void)
{
    if (!clip_ready())
        return 0;
    (void)clip_look();
    return clip_st->count;
}

int app_clip_info(int i, AppClipInfo *info)
{
    Clip *c;

    if (clip_st == NULL || i < 0 || i >= clip_st->count)
        return GE_RANGE;
    if (i == 0)
        (void)render(CLIP_TEXT, 0);     /* its first line is shown */
    c = &clip_st->c[i];
    info->serial = c->serial;
    info->time = c->time;
    info->forms = (u8)(c->forms | (i == 0 ? clip_st->offered : 0));
    info->len = c->forms ? c->len[clip_index(c->forms)] : 0;
    memcpy(info->from, c->from, sizeof info->from);
    memcpy(info->first, c->first, sizeof info->first);
    return GE_OK;
}

int app_clip_use(int i)
{
    ClipState *s = clip_st;
    Clip c;
    int rc = GE_OK;

    if (s == NULL || i < 0 || i >= s->count)
        return GE_RANGE;
    if (i == 0)
        return GE_OK;
    app_clip_settle(NULL);
    clip_file_stop();
    clip_file_shut();
    c = s->c[i];
    memmove(&s->c[1], &s->c[0], (u16)(i * sizeof(Clip)));
    c.time = GUS_MAX(os_time(), s->c[1].time + 1);
    c.serial = ++s->serial;
    s->c[0] = c;
    if (c.loaded) {
        if (c.saved)
            clip_file_remove(&s->c[0]);
        s->dirty = 1;
    } else {
        rc = clip_file_again(&s->c[0]);
        if (rc != GE_OK)
            take_out(0);
    }
    return rc;
}

int app_clip_drop(int i)
{
    ClipState *s;

    if (!clip_ready())
        return GE_NOMEM;
    s = clip_st;
    if (i >= s->count)
        return GE_RANGE;
    if (i <= 0) {
        s->offered = 0;
        s->doing = 0;
    }
    clip_file_stop();
    do {
        if (s->count == 0)
            break;
        if (i <= 0)
            (void)clip_file_done(&s->c[0]);
        if (s->c[GUS_MAX(i, 0)].file != 0)
            clip_file_remove(&s->c[GUS_MAX(i, 0)]);
        take_out(GUS_MAX(i, 0));
    } while (i < 0);
    return GE_OK;
}

/* ================= the session ================= */

void app_clip_open(void)
{
    if (clip_ready())
        clip_st->open = 1;
}

void app_clip_line_put(const char *s, u16 n)
{
    (void)app_clip_put_text("field", s, n);
}

void app_clip_line_get(char *buf, u16 size)
{
    char *end;
    i16 n = 0;

    if (app_clip_want(CLIP_TEXT) == GE_OK)
        n = app_clip_read(0, CLIP_TEXT, 0, buf, (u16)(size - 1));
    buf[GUS_MAX(n, 0)] = 0;
    end = strchr(buf, '\n');
    if (end != NULL)
        *end = 0;
}

int app_clip_idle(void *ctx)
{
    if (clip_st == NULL || !clip_st->dirty || !clip_st->open ||
        clip_st->fresh || os_names_83() || !tui_resting())
        return 0;
    return clip_idle_work();
}

int clip_idle_work(void)
{
    ClipState *s = clip_st;
    int i;

    if (s->saving)
        return clip_file_slice(0) >= 0;
    if (s->offered) {
        (void)render(s->offered, 1);
        return 1;
    }
    for (i = s->count - 1; i >= 0; i--)
        if (!s->c[i].saved)
            return clip_file_slice(i) >= 0;
    s->dirty = 0;
    return 0;
}

void app_clip_forget(void)
{
    int i;

    if (clip_st == NULL)
        return;
    app_clip_giveup();
    clip_file_abort();
    for (i = 0; i < clip_st->count; i++)
        clip_unload(&clip_st->c[i]);
    mem_pfree(clip_st);
    clip_st = NULL;
    memset(clip_convs, 0, sizeof clip_convs);
}

void app_clip_close(void)
{
    int i;

    if (clip_st == NULL)
        return;
    app_clip_giveup();
    app_clip_settle(NULL);
    clip_file_stop();
    for (i = clip_st->count - 1; clip_st->open && i >= 0; i--)
        if (!clip_st->c[i].saved && clip_file_save(i) != GE_OK)
            break;
    app_clip_forget();
}
