/* plkeys.c -- what Plan asks of a task again and again (its status, priority,
 * level and dates) in six bytes a task, which the index beside the file keeps
 * (RecKeys): the views, the outline, the scheduler and the reminders look
 * there and not at the text. */
#include "pl_int.h"
#include "gusres.h"
#include <string.h>

#define NAME PL_KEYS

/* ================= fields ================= */

void pl_map(PlMap *m, const RecSet *s)
{
    const char *p = tui_str(STR_PL_SCHEMA);
    char name[REC_NAME_MAX];
    int i, f;
    u16 n;

    m->keys = rec_keys_of(s, NAME);
    if (m->keys != NULL) {
        memcpy(m->f, ((const PlKeyCtx *)rec_keys_ctx(m->keys))->map.f, sizeof m->f);
        return;
    }
    memset(m->f, 0, sizeof m->f);
    for (i = 0; i < PF_COUNT; i++) {
        p = gus_strstr(p, "%field ", 0);
        if (p == NULL)
            return;
        p += 7;
        for (n = 0; p[n] != ' ' && n < sizeof name - 1; n++)
            name[n] = p[n];
        name[n] = 0;
        f = rec_field(s, name);         /* merged at opening: it is there */
        m->f[i] = (u8)GUS_MAX(f, 0);
    }
}

static i32 number(const RecSet *s, const PlMap *m, RecNo no, int f, i32 none)
{
    i32 v;

    return rec_get_num(s, no, m->f[f], &v) ? v : none;
}

/* The place of a word in a field of the schema's own choices. Comparing the few
 * words takes half as long as reading the list of them. */
static int word_of(const RecSet *s, const PlMap *m, RecNo no, int f,
                   const char *const *words, int none)
{
    char buf[10];
    int i;

    if (rec_get(s, no, m->f[f], buf, sizeof buf) == 0)
        return none;
    for (i = 0; words[i] != NULL; i++)
        if (strcmp(buf, words[i]) == 0)
            return i;
    return (int)number(s, m, no, f, none);      /* typed by hand: "Done" */
}

static int read_status(const RecSet *s, const PlMap *m, RecNo no)
{
    static const char *const words[] = {
        "todo", "doing", "waiting", "done", NULL
    };

    return word_of(s, m, no, PF_STATUS, words, PL_TODO);
}

static int read_prio(const RecSet *s, const PlMap *m, RecNo no)
{
    static const char *const words[] = { "high", "normal", "low", NULL };

    return word_of(s, m, no, PF_PRIO, words, PL_NORMAL);
}

static int read_level(const RecSet *s, const PlMap *m, RecNo no)
{
    i32 v = number(s, m, no, PF_LEVEL, 0);

    return (int)(v < 0 ? 0 : GUS_MIN(v, 99));
}

/* ================= keys ================= */

/* Two digits, 255 if they are none. */
static u8 two(const u8 *p)
{
    const u8 a = (u8)(p[0] - '0'), b = (u8)(p[1] - '0');

    return (u8)(a > 9 || b > 9 ? 255 : 10 * a + b);
}

/* Reads a date as it is mostly stored, of 1970 to 2099; PL_NO_DAY: it is not
 * so. No long numbers: this runs for each date of a file. */
static u16 quick_day(const u8 *p)
{
    static const u16 before[] = {
        0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334, 365
    };
    const u8 c = two(p), y = two(p + 2), m = two(p + 5), d = two(p + 8);
    u16 year;
    int leap;

    if ((c != 19 && c != 20) || y > 99 || (c == 19 && y < 70) || m < 1 ||
        m > 12 || p[4] != '-' || p[7] != '-' || d < 1)
        return PL_NO_DAY;
    year = (u16)(c == 19 ? y - 70 : y + 30);    /* since 1970 */
    leap = (y & 3) == 0 && m > 2;
    if (d > before[m] - before[m - 1] + ((y & 3) == 0 && m == 2))
        return PL_NO_DAY;
    return (u16)(year * 365U + ((year + 1U) >> 2) + before[m - 1] +
                 (u16)leap + d - 1);
}

/* A date of a key. Dates that do not fit are marked. */
static u16 short_day(const u8 *p, u16 n, u8 *odd)
{
    char text[12];
    i32 day;
    u16 quick;

    if (n == 0)
        return PL_NO_DAY;
    quick = n == 10 ? quick_day(p) : PL_NO_DAY;
    if (quick != PL_NO_DAY)
        return quick;
    n = (u16)GUS_MIN(n, sizeof text - 1);
    memcpy(text, p, n);
    text[n] = 0;
    if (!rec_num_parse(REC_T_DATE, "", text, &day))
        return PL_NO_DAY;
    if (day >= 0 && day < (i32)PL_NO_DAY)
        return (u16)day;
    *odd = 1;
    return (u16)(day < 0 ? 0 : PL_NO_DAY - 1);
}

/* The key of a task (RecKeyFn). Its columns are passed over once. */
static void make_key(void *ctx, RecNo no, void *key)
{
    static const u8 want[] = {
        PF_LEVEL, PF_STATUS, PF_PRIO, PF_START, PF_DUE, PF_REMIND, PF_AFTER
    };
    const PlKeyCtx *c = (const PlKeyCtx *)ctx;
    PlKey *k = (PlKey *)key;
    const u8 *rec, *p, *end;
    int i, at = 0, f, status = PL_TODO, prio = PL_NORMAL, level = 0;
    u8 odd = 0, slow = 0;
    u16 n;
    MemH h;

    p = rec = rec_lock(c->set, no, &n, &h);
    end = rec + n;
    k->look = 0;
    for (i = 0; i < (int)GUS_COUNT(want); i++) {
        f = c->map.f[want[i]];
        if (f < at) {
            p = rec;
            at = 0;
        }
        p = rec_col(p, end, f - at, &n);
        at = f;
        switch (want[i]) {
        case PF_LEVEL:
            if (n == 1 && (u8)(*p - '0') <= 9)
                level = *p - '0';
            else if (n > 0)
                slow = 1;
            break;
        case PF_STATUS:
            if (n == 4 && memcmp(p, "done", 4) == 0)
                status = PL_DONE;
            else if (n == 5 && memcmp(p, "doing", 5) == 0)
                status = PL_DOING;
            else if (n > 0 && !(n == 4 && memcmp(p, "todo", 4) == 0))
                slow = 1;
            break;
        case PF_PRIO:
            if (n > 0 && !(n == 6 && memcmp(p, "normal", 6) == 0))
                slow = 1;
            break;
        case PF_START:
            k->start = short_day(p, n, &odd);
            break;
        case PF_DUE:
            k->due = short_day(p, n, &odd);
            break;
        case PF_REMIND:
            k->look = (u8)(k->look | (n > 0 ? PL_K_REMIND : 0));
            break;
        default:
            k->look = (u8)(k->look | (n > 0 ? PL_K_AFTER : 0));
            break;
        }
    }
    mem_unlock(h);
    if (slow) {
        level = read_level(c->set, &c->map, no);
        status = read_status(c->set, &c->map, no);
        prio = read_prio(c->set, &c->map, no);
        status = status < 0 ? PL_TODO : GUS_MIN(status, 7);
        prio = prio < 0 ? PL_NORMAL : GUS_MIN(prio, 3);
    }
    k->level = (u8)level;
    k->look = (u8)(k->look | status << PL_K_STATUS | prio << PL_K_PRIO |
                   (odd ? PL_K_ODD : 0));
}

void pl_key(const RecSet *s, const PlMap *m, RecNo no, PlKey *k)
{
    PlKeyCtx c;

    if (m->keys != NULL) {
        rec_keys_get(m->keys, no, k);
        return;
    }
    memset(k, 0, sizeof *k);
    k->due = k->start = PL_NO_DAY;
    if (rec_id(s, no) == 0)
        return;
    c.set = s;                          /* a set that is not a plan's own */
    c.map = *m;
    make_key(&c, no, k);
}

/* ================= tasks ================= */

int pl_status(const RecSet *s, const PlMap *m, RecNo no)
{
    PlKey k;

    pl_key(s, m, no, &k);
    return k.look >> PL_K_STATUS;
}

int pl_prio(const RecSet *s, const PlMap *m, RecNo no)
{
    PlKey k;

    pl_key(s, m, no, &k);
    return k.look >> PL_K_PRIO & 3;
}

int pl_level(const RecSet *s, const PlMap *m, RecNo no)
{
    PlKey k;

    pl_key(s, m, no, &k);
    return k.level;
}

i32 pl_date(const RecSet *s, const PlMap *m, RecNo no, int f)
{
    PlKey k;
    u16 day;

    if (f == PF_DUE || f == PF_START) {
        pl_key(s, m, no, &k);
        day = f == PF_DUE ? k.due : k.start;
        if (day == PL_NO_DAY)
            return PLAN_NO_DATE;
        if (!(k.look & PL_K_ODD))
            return (i32)day;
    }
    return number(s, m, no, f, PLAN_NO_DATE);
}

/* ================= the document type ================= */

/* The keys belong to the set, for as long as that is there. */
static int with_keys(void **model, int rc)
{
    RecSet *s;
    PlKeyCtx *c;
    RecKeys *k;

    if (rc != GE_OK)
        return rc;
    s = (RecSet *)*model;
    c = (PlKeyCtx *)mem_pcalloc(sizeof *c);
    if (c != NULL) {
        pl_map(&c->map, s);
        c->set = s;
        if (rec_keys_new(&k, s, NAME, sizeof(PlKey), make_key, c) == GE_OK)
            return GE_OK;
        mem_pfree(c);
    }
    rec_type_destroy(s);
    *model = NULL;
    return GE_NOMEM;
}

static int create(void **m)
{
    return with_keys(m, rec_type_create(m, tui_str(STR_PL_SCHEMA)));
}

static int load(void **m, IoRd *r)
{
    return with_keys(m, rec_type_load(m, r, tui_str(STR_PL_SCHEMA)));
}

static void destroy(void *m)
{
    RecKeys *k = m != NULL ? rec_keys_of((const RecSet *)m, NAME) : NULL;

    if (k != NULL) {
        mem_pfree(rec_keys_ctx(k));
        rec_keys_free(k);
    }
    rec_type_destroy(m);
}

const DocType pl_type = {
    "plan", "grf", create, load, rec_type_save, destroy, rec_type_complete,
    rec_type_apply, rec_type_invert, rec_type_set_rev, rec_type_get_rev,
    &rec_type_names, NULL, &rec_type_steps
};
