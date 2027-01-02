/* plical.c -- tasks as iCalendar (PL-8): the VTODO components of RFC 5545.
 * docs/formats/plan.md says what becomes of what.
 *
 * Reading adds the tasks in the order of the file and notes a hash of each
 * UID, that of the parent, and links to the tasks each depends on. Then the
 * hashes are resolved, and the tasks get their places in the outline. */
#include "pl_int.h"
#include "gusdate.h"
#include "guschar.h"
#include "gusres.h"
#include <string.h>

#define VALUE REC_TEXT_MAX      /* longest value read */
#define LINE_BYTES (VALUE + 128U)
#define FOLD_AT 75              /* bytes of a line written */
#define LEVELS 100
#define LINKS_MAX 5000U         /* dependencies in a file */

typedef struct Link {           /* a task comes after another */
    u32 uid;
    u16 task;
} Link;

typedef struct Todo {           /* what is known of the one being read */
    i32 start, due;             /* minutes since 1970, or PLAN_NO_DATE */
    i32 remind, before;         /* a time, or minutes from the due date */
    u8 waiting;
    char rule[160];
} Todo;

typedef struct In {
    IoRd *r;
    Doc *d;
    PlMap m;
    RecDraft *draft;            /* used for one task after the other */
    RecBulk *bulk;              /* tasks that are to be added */
    char *line;                 /* the line, in the buffer of the file or in */
    char *room;                 /* this one, where it is put together */
    char *val;                  /* a value, decoded */
    char *note;                 /* the notes so far */
    u8 cut;                     /* the line did not fit */
    char name[PL_NAME];         /* of the calendar */
    MemH uid, parent;           /* u32 each, by number in the file */
    MemH link;                  /* Link */
    u16 n, most, links, link_room;
    u32 chain[LEVELS];          /* UIDs of the last task and those above it */
    u8 deep;                    /* so many */
    u32 first;                  /* id of task 0 */
    i32 last;                   /* position before it */
    Todo t;
} In;

/* ================= lines and values ================= */

/* Adds the next line of the file to in->room from n on. Returns the new
 * length, or -1 at the end of the file. */
static i16 add_line(In *in, u16 n)
{
    int c = io_getc(in->r);

    if (c < 0)
        return -1;
    for (; c >= 0 && c != '\n'; c = io_getc(in->r)) {
        if (c == '\r' || c == 0)
            continue;
        if (n < LINE_BYTES - 1)
            in->room[n++] = (char)c;
        else
            in->cut = 1;
    }
    in->room[n] = 0;
    return (i16)n;
}

/* The next property if it is one line, all of it in the buffer of the file,
 * and stays there: 0 if not. */
static int line_at_once(In *in)
{
    IoRd *r = in->r;
    char *p, *end, *stop;
    u16 left = (u16)(r->len - r->pos);

    if (r->buf == NULL || left < 2)
        return 0;
    p = (char *)r->buf + r->pos;
    stop = p + GUS_MIN(left - 1U, LINE_BYTES - 1U);
    for (end = p; end < stop && *end != '\n' && *end != 0; end++)
        ;
    if (end == stop || *end == 0 || end[1] == ' ' || end[1] == '\t')
        return 0;
    /* A text in UTF-8 may become longer. */
    if (io_high((u8 *)p, (u8 *)end) != (u8 *)end)
        return 0;
    r->pos = (u16)(r->pos + (end - p) + 1);
    if (end > p && end[-1] == '\r')
        end--;
    *end = 0;
    in->line = p;
    return 1;
}

/* Reads a property with its continuation lines. Returns 0 at the end. */
static int next_prop(In *in)
{
    i16 n, more;
    int c;

    in->cut = 0;
    if (line_at_once(in))
        return 1;
    in->line = in->room;
    n = add_line(in, 0);
    while (n >= 0 && ((c = io_peek(in->r)) == ' ' || c == '\t')) {
        (void)io_getc(in->r);
        more = add_line(in, (u16)n);
        if (more < 0)
            break;
        n = more;
    }
    return n >= 0;
}

/* A text without its backslashes, in in->val. */
static const char *text_of(In *in, const char *s)
{
    char *q = in->val, *end = in->val + VALUE;

    for (; *s && q < end; s++) {
        if (*s == '\\' && s[1]) {
            s++;
            *q++ = (char)(*s == 'n' || *s == 'N' ? '\n' : *s);
        } else {
            *q++ = *s;
        }
    }
    *q = 0;
    return in->val;
}

/* FNV-1a; 0 is no UID. */
static u32 hash_of(const char *s)
{
    u32 h = 0x811C9DC5UL;

    for (; *s; s++)
        h = (h ^ (u8)*s) * 16777619UL;
    return h != 0 ? h : 1;
}

/* A date, or a date and time, as minutes in local time. */
static int stamp_of(const char *s, i32 *min)
{
    i32 day, hm = 0;
    int n = gus_date_read(s, &day), i;
    u32 t;

    if (n == 0)
        return 0;
    *min = day * 1440;
    s += n;
    if (*s != 'T')
        return 1;
    for (i = 1; i <= 4; i++) {
        if (!gus_isdigit((u8)s[i]))
            return 1;
        hm = hm * 10 + (s[i] - '0');
    }
    *min += hm / 100 * 60 + hm % 100;
    while (gus_isdigit((u8)s[i]))
        i++;
    if (s[i] == 'Z' && *min > 0) {
        t = (u32)*min * 60;
        *min += os_tz_offset(t) / 60;
    }
    return 1;
}

/* "-P1DT2H30M" in minutes. */
static int span_of(const char *s, i32 *min)
{
    int minus = *s == '-', n;
    i32 v, all = 0;

    s += *s == '-' || *s == '+';
    if (*s++ != 'P')
        return 0;
    while (*s) {
        if (*s == 'T') {
            s++;
            continue;
        }
        n = gus_isdigit((u8)*s) ? gus_atoi(s, &v) : 0;
        if (n == 0 || v > 100000L)
            return 0;
        s += n;
        all += *s == 'W' ? v * 10080 : *s == 'D' ? v * 1440
            : *s == 'H' ? v * 60 : *s == 'M' ? v : 0;
        if (*s)
            s++;
    }
    *min = minus ? -all : all;
    return 1;
}

/* ================= properties ================= */

static int put(In *in, int f, const char *s)
{
    return *s ? rec_draft_set(in->draft, in->m.f[f], s) : GE_OK;
}

static int put_num(In *in, int f, int type, i32 v)
{
    char buf[24];

    rec_num_text(type, "", v, buf, sizeof buf);
    return put(in, f, buf);
}

static int add_note(In *in, const char *s)
{
    if (*s == 0)
        return GE_OK;
    if (strlen(in->note) + strlen(s) + 2 > VALUE)
        return GE_TOOBIG;
    if (in->note[0])
        gus_strlcat(in->note, "\n", VALUE + 1);
    gus_strlcat(in->note, s, VALUE + 1);
    return GE_OK;
}

/* Words separated by commas, added to the tags. */
static int add_tags(In *in, const char *s)
{
    char all[160];
    u16 n = rec_draft_get(in->draft, in->m.f[PF_TAGS], all, sizeof all);

    if (n + strlen(s) + 2 > sizeof all)
        return GE_OK;
    if (n > 0)
        gus_strlcat(all, ",", sizeof all);
    gus_strlcat(all, s, sizeof all);
    return put(in, PF_TAGS, all);
}

/* Whether a name is this one, in any case; most differ in the first letter. */
#define is(name, want) \
    (((u8)(*(name) ^ *(want)) & 0xDF) == 0 && same(name, want))

static int same(const char *s, const char *name)
{
    /* The names are letters and '-'. */
    for (; *name; s++, name++)
        if (((u8)(*s ^ *name) & 0xDF) != 0)
            return 0;
    return *s == 0;
}

static int put_status(In *in, const char *v)
{
    return put(in, PF_STATUS, is(v, "IN-PROCESS") ? "doing"
               : is(v, "COMPLETED") || is(v, "CANCELLED") ? "done" : "todo");
}

static int put_priority(In *in, const char *v)
{
    i32 n = 0;

    (void)gus_atoi(v, &n);
    return put(in, PF_PRIO, n >= 1 && n <= 4 ? "high" : n > 5 ? "low"
               : "normal");
}

/* The task belongs to another, or comes after it. */
static int relate(In *in, const char *params, const char *uid)
{
    u32 h = hash_of(uid);
    Link *l;
    int rc;

    if (gus_strstr(params, "RELTYPE", 1) == NULL ||
        gus_strstr(params, "PARENT", 1) != NULL) {
        ((u32 *)mem_lock(in->parent))[in->n] = h;
        mem_unlock(in->parent);
        return GE_OK;
    }
    if (gus_strstr(params, "DEPENDS-ON", 1) == NULL &&
        gus_strstr(params, "FINISHTOSTART", 1) == NULL)
        return GE_OK;
    if (in->links == in->link_room) {
        if (in->link_room >= LINKS_MAX)
            return GE_TOOBIG;
        rc = mem_resize(in->link, (u16)((in->link_room + 100U) *
                                        sizeof(Link)));
        if (rc != GE_OK)
            return rc;
        in->link_room = (u16)(in->link_room + 100);
    }
    l = (Link *)mem_lock(in->link) + in->links++;
    l->uid = h;
    l->task = in->n;
    mem_unlock(in->link);
    return GE_OK;
}

/* A property of an alarm. */
static void take_alarm(In *in, const char *name, const char *value)
{
    if (!is(name, "TRIGGER") || in->t.remind != PLAN_NO_DATE ||
        in->t.before != PLAN_NO_DATE)
        return;
    if (!span_of(value, &in->t.before))
        (void)stamp_of(value, &in->t.remind);
}

/* A property of a task. */
static int take(In *in, const char *name, const char *params,
                const char *value)
{
    i32 v;

    if (is(name, "SUMMARY"))
        return put(in, PF_TITLE, text_of(in, value));
    if (is(name, "DESCRIPTION") || is(name, "COMMENT"))
        return add_note(in, text_of(in, value));
    if (is(name, "UID")) {
        ((u32 *)mem_lock(in->uid))[in->n] = hash_of(value);
        mem_unlock(in->uid);
    } else if (is(name, "STATUS"))
        return put_status(in, value);
    else if (is(name, "X-GUS-STATUS"))
        in->t.waiting = (u8)is(value, "WAITING");
    else if (is(name, "PRIORITY"))
        return put_priority(in, value);
    else if (is(name, "DTSTART"))
        (void)stamp_of(value, &in->t.start);
    else if (is(name, "DUE"))
        (void)stamp_of(value, &in->t.due);
    else if (is(name, "COMPLETED")) {
        if (stamp_of(value, &v))
            return put_num(in, PF_DONE, REC_T_DATE, v / 1440);
    } else if (is(name, "CATEGORIES"))
        return add_tags(in, text_of(in, value));
    else if (is(name, "X-GUS-LIST"))
        return put(in, PF_LIST, text_of(in, value));
    else if (is(name, "X-GUS-SOURCE") || is(name, "URL"))
        return put(in, PF_SOURCE, text_of(in, value));
    else if (is(name, "RRULE"))
        gus_strlcpy(in->t.rule, value, sizeof in->t.rule);
    else if (is(name, "RELATED-TO"))
        return relate(in, params, value);
    return GE_OK;
}

/* Cuts up in->line. Returns 0 if it is no property. */
static int cut_up(In *in, const char **params, char **value)
{
    char *p = in->line;
    int quoted = 0;

    for (; *p && (quoted || *p != ':'); p++)
        if (*p == '"')
            quoted = !quoted;
    if (*p == 0)
        return 0;
    *p = 0;
    *value = p + 1;
    (void)io_text_import(*value, in->line == in->room
                         ? (u16)(LINE_BYTES - (*value - in->line))
                         : (u16)(strlen(*value) + 1));
    p = strchr(in->line, ';');
    if (p != NULL)
        *p++ = 0;
    *params = p != NULL ? p : "";
    return 1;
}

/* ================= a task ================= */

/* One bit, or none. */
static int single(u32 bits)
{
    return (bits & (bits - 1)) == 0;
}

/* Which of our repeats a rule is, -1 if none. */
static int rule_of(const GusRep *r)
{
    int i, days = 0, special = 0;

    for (i = 0; i < 7; i++) {
        days += r->days[i] != 0;
        special |= r->days[i] & ~GUS_REP_EACH;
    }
    if (special || r->mdays_back)
        return -1;
    switch (r->freq) {
    case GUS_REP_DAILY:
        return days == 0 && r->mdays == 0 && r->months == 0 ? PL_DAILY : -1;
    case GUS_REP_WEEKLY:
        if (r->months)
            return -1;
        if (days == 5 && r->days[0] == 0 && r->days[6] == 0 && r->every == 1)
            return PL_WEEKDAYS;
        return days <= 1 ? PL_WEEKLY : -1;
    }
    /* With pos -1 it is what rule_text() writes for the end of a month. */
    if (days || (r->pos == 0 ? !single(r->mdays) : r->pos != -1))
        return -1;
    if (r->freq == GUS_REP_MONTHLY)
        return r->months == 0 ? PL_MONTHLY : -1;
    return single(r->months) ? PL_YEARLY : -1;
}

static int put_rule(In *in, i32 day)
{
    static const char *const names[] = {
        "daily", "weekdays", "weekly", "monthly", "yearly"
    };
    char buf[200];
    GusRep r;
    int k = gus_rep_parse(in->t.rule, &r) == GE_OK ? rule_of(&r) : -1, rc;

    if (k < 0 || day == PLAN_NO_DATE) {
        gus_fmt(buf, sizeof buf, tui_str(STR_PL_ICAL_RULE), in->t.rule);
        return add_note(in, buf);
    }
    rc = put(in, PF_REPEAT, names[k]);
    if (rc == GE_OK && r.every > 1)
        rc = put_num(in, PF_EVERY, REC_T_INT, r.every);
    if (rc == GE_OK && r.count > 0)
        r.until = pl_nth(k, (int)GUS_MIN(r.every, 1000), day,
                         (i32)r.count - 1);
    if (rc == GE_OK && r.until != GUS_DAY_NONE)
        rc = put_num(in, PF_UNTIL, REC_T_DATE, r.until);
    return rc == GE_OK ? put_num(in, PF_ANCHOR, REC_T_DATE, day) : rc;
}

/* A position as the file has it: ten digits. */
static void pos_text(char *buf, i32 pos)
{
    char *p = buf + 10;

    gus_utoa((u32)pos, buf);
    p -= strlen(buf);
    memmove(p, buf, strlen(buf) + 1);
    while (p > buf)
        *--p = '0';
}

/* What needs more than one property. */
static int complete(In *in)
{
    Todo *t = &in->t;
    i32 at = t->due != PLAN_NO_DATE ? t->due : t->start;
    int rc = GE_OK;
    char buf[12];

    /* A repeating task must have a start in iCalendar, ours need none. */
    if (t->rule[0] && t->start == t->due)
        t->start = PLAN_NO_DATE;
    if (t->start != PLAN_NO_DATE)
        rc = put_num(in, PF_START, REC_T_DATE, t->start / 1440);
    if (rc == GE_OK && t->due != PLAN_NO_DATE)
        rc = put_num(in, PF_DUE, REC_T_DATE, t->due / 1440);
    if (rc == GE_OK && t->rule[0])
        rc = put_rule(in, at != PLAN_NO_DATE ? at / 1440 : at);
    if (t->before != PLAN_NO_DATE && at != PLAN_NO_DATE)
        t->remind = at + t->before;
    if (rc == GE_OK && t->remind != PLAN_NO_DATE)
        rc = put_num(in, PF_REMIND, REC_T_STAMP, t->remind);
    if (rc == GE_OK && t->waiting)
        rc = put(in, PF_STATUS, "waiting");
    if (rc == GE_OK && rec_draft_get(in->draft, in->m.f[PF_STATUS], NULL, 0)
        == 0)
        rc = put(in, PF_STATUS, "todo");
    if (rc == GE_OK && rec_draft_get(in->draft, in->m.f[PF_PRIO], NULL, 0)
        == 0)
        rc = put(in, PF_PRIO, "normal");
    if (rc == GE_OK && rec_draft_get(in->draft, in->m.f[PF_LIST], NULL, 0)
        == 0)
        rc = put(in, PF_LIST, in->name);
    if (rc == GE_OK)
        rc = put(in, PF_NOTE, in->note);
    pos_text(buf, in->last + ((i32)in->n + 1) * PL_STEP);
    return rc == GE_OK ? put(in, PF_POS, buf) : rc;
}

/* The level of the task, if the one it belongs to is the last one read or one
 * above that, as in files that we wrote: arrange() then has less to do. */
static int put_level(In *in)
{
    u32 parent = ((const u32 *)mem_lock(in->parent))[in->n], uid;
    int level = 0;

    mem_unlock(in->parent);
    uid = ((const u32 *)mem_lock(in->uid))[in->n];
    mem_unlock(in->uid);
    if (parent != 0)
        for (level = in->deep; level > 0 && in->chain[level - 1] != parent; )
            level--;
    level = GUS_MIN(level, LEVELS - 1);
    in->chain[level] = uid;
    in->deep = (u8)(level + 1);
    return level > 0 ? put_num(in, PF_LEVEL, REC_T_INT, level) : GE_OK;
}

/* Reads up to END:VTODO and adds the task. */
static int read_todo(In *in, int flags)
{
    u32 id;
    const char *params;
    char *value;
    int rc = GE_OK, alarm = 0;

    memset(&in->t, 0, sizeof in->t);
    in->t.start = in->t.due = in->t.remind = in->t.before = PLAN_NO_DATE;
    in->note[0] = 0;
    while (rc == GE_OK && next_prop(in)) {
        if ((*in->line & 0xDF) == 'E' &&
            gus_strnicmp(in->line, "END:VTODO", 9) == 0)
            break;
        if (in->cut)
            return GE_TOOBIG;
        if (!cut_up(in, &params, &value))
            continue;
        if (is(in->line, "BEGIN"))
            alarm++;
        else if (is(in->line, "END"))
            alarm--;
        else if (alarm)
            take_alarm(in, in->line, value);
        else
            rc = take(in, in->line, params, value);
    }
    if (rc == GE_OK)
        rc = complete(in);
    if (rc == GE_OK)
        rc = put_level(in);
    if (rc == GE_OK)
        rc = rec_bulk_add(in->bulk, in->draft, flags, &id);
    if (rc == GE_OK && in->n == 0)
        in->first = id;                 /* the others get the next ones */
    return rc;
}

/* ================= the outline ================= */

/* Room for one more task. */
static int grow(In *in)
{
    u16 bytes;
    int rc;

    if (in->n < in->most)
        return GE_OK;
    if (in->most >= REC_MAX)
        return GE_TOOBIG;
    in->most = (u16)GUS_MIN(in->most + 250U, REC_MAX);
    bytes = (u16)(in->most * 4U);
    rc = mem_resize(in->uid, bytes);
    return rc == GE_OK ? mem_resize(in->parent, bytes) : rc;
}

static u16 get(const u16 *a, u16 i)
{
    return i == REC_NONE ? REC_NONE : a[i];
}

/* The task with a UID; REC_NONE. table: numbers by hash, `mask` + 1. */
static u16 find_uid(const u32 *uid, const u16 *table, u16 mask, u32 h)
{
    u16 i = (u16)(h & mask);

    while (table[i] != REC_NONE && uid[table[i]] != h)
        i = (u16)((i + 1) & mask);
    return table[i];
}

/* Gives the tasks that belong to others their places: goes through them as
 * the outline does. up, down, next: parent, first subtask, the next one of the
 * same parent. */
static int arrange(In *in, const u16 *up, const u16 *down, const u16 *next)
{
    const RecSet *s = rec_of(in->d);
    u16 at, i, order = 0;
    int level, rc = GE_OK;
    char buf[12];

    for (i = 0; i < in->n && rc == GE_OK; i++) {
        if (up[i] != REC_NONE)
            continue;
        for (at = i, level = 0; at != REC_NONE && rc == GE_OK; ) {
            if (at != order) {
                pos_text(buf, in->last + ((i32)order + 1) * PL_STEP);
                rc = rec_set(in->d, in->first + at, in->m.f[PF_POS], buf,
                             DOC_JOIN);
            }
            if (rc == GE_OK && level !=
                pl_level(s, &in->m, pl_find(s, in->first + at)))
                rc = rec_set_num(in->d, in->first + at, in->m.f[PF_LEVEL],
                                 level, DOC_JOIN);
            order++;
            if (down[at] != REC_NONE) {
                at = down[at];
                level++;
                continue;
            }
            while (at != REC_NONE && level > 0 && next[at] == REC_NONE) {
                at = up[at];
                level--;
            }
            at = level > 0 ? get(next, at) : REC_NONE;
        }
    }
    return rc;
}

/* Turns UIDs of parents into links. The last task comes first, so that the
 * subtasks of one end up in the order of the file. */
static void adopt(const In *in, const u16 *table, u16 mask, u16 *up,
                  u16 *down, u16 *next)
{
    const u32 *uid = (const u32 *)mem_lock(in->uid);
    const u32 *parent = (const u32 *)mem_lock(in->parent);
    u16 i, k, p;

    for (i = 0; i < in->n; i++)
        up[i] = down[i] = next[i] = REC_NONE;
    for (i = in->n; i-- > 0; ) {
        if (parent[i] == 0)
            continue;
        p = find_uid(uid, table, mask, parent[i]);
        for (k = p; k != REC_NONE && k != i; k = up[k])
            ;
        if (p == REC_NONE || k == i)
            continue;                   /* not here, or a circle */
        up[i] = p;
        next[i] = down[p];
        down[p] = i;
    }
    mem_unlock(in->parent);
    mem_unlock(in->uid);
}

/* What the tasks come after. */
static int connect(const In *in, const u16 *table, u16 mask)
{
    const RecSet *s = rec_of(in->d);
    char list[120];
    Link l;
    u16 i, k;
    int rc = GE_OK, back = 0;

    for (i = 0; i < in->links && rc == GE_OK; i++) {
        l = ((const Link *)mem_lock(in->link))[i];
        mem_unlock(in->link);
        k = find_uid((const u32 *)mem_lock(in->uid), table, mask, l.uid);
        mem_unlock(in->uid);
        /* There is no circle as long as all come after earlier ones. */
        back |= k != REC_NONE && k >= l.task;
        if (k == REC_NONE || (back &&
            pl_depends(s, &in->m, in->first + k, in->first + l.task)))
            continue;
        rec_get(s, pl_find(s, in->first + l.task), in->m.f[PF_AFTER], list,
                sizeof list);
        if (strlen(list) + 12 > sizeof list)
            continue;
        if (list[0])
            gus_strlcat(list, ",", sizeof list);
        gus_utoa(in->first + k, list + strlen(list));
        rc = rec_set(in->d, in->first + l.task, in->m.f[PF_AFTER], list,
                     DOC_JOIN);
    }
    return rc;
}

static int resolve(In *in)
{
    u16 size = 16, bytes = (u16)(in->n * 2U), i, k;
    u16 *table, *up, *down, *next;
    const u32 *uid;
    int rc = GE_NOMEM;

    while (size < 0x2000 && size < in->n + in->n / 4 + 1U)
        size = (u16)(size * 2);
    table = (u16 *)mem_palloc((u16)(size * 2U));
    up = (u16 *)mem_palloc(bytes);
    down = (u16 *)mem_palloc(bytes);
    next = (u16 *)mem_palloc(bytes);
    if (table != NULL && up != NULL && down != NULL && next != NULL) {
        memset(table, 0xFF, (u16)(size * 2U));
        uid = (const u32 *)mem_lock(in->uid);
        for (i = 0; i < in->n; i++) {
            if (uid[i] == 0)
                continue;
            for (k = (u16)(uid[i] & (size - 1)); table[k] != REC_NONE; )
                k = (u16)((k + 1) & (size - 1));
            table[k] = i;
        }
        mem_unlock(in->uid);
        adopt(in, table, (u16)(size - 1), up, down, next);
        rc = arrange(in, up, down, next);
        if (rc == GE_OK)
            rc = connect(in, table, (u16)(size - 1));
    }
    mem_pfree(next);
    mem_pfree(down);
    mem_pfree(up);
    mem_pfree(table);
    return rc;
}

/* ================= reading a file ================= */

static int read_all(In *in, RecStepFn step, void *ctx)
{
    const char *params;
    char *value;
    int rc = GE_OK, found = 0, end;

    while (rc == GE_OK && next_prop(in)) {
        if (!cut_up(in, &params, &value))
            continue;
        if (is(in->line, "BEGIN") && is(value, "VCALENDAR"))
            found = 1;
        if (is(in->line, "X-WR-CALNAME"))
            gus_strlcpy(in->name, text_of(in, value), sizeof in->name);
        if (!is(in->line, "BEGIN") || !is(value, "VTODO"))
            continue;
        rc = grow(in);
        if (rc != GE_OK)
            break;
        ((u32 *)mem_lock(in->uid))[in->n] = 0;
        mem_unlock(in->uid);
        ((u32 *)mem_lock(in->parent))[in->n] = 0;
        mem_unlock(in->parent);
        rec_draft_clear(in->draft);
        rc = read_todo(in, in->n > 0 ? DOC_JOIN : 0);
        if (rc == GE_OK)
            in->n++;
        if (rc == GE_OK && step != NULL)
            rc = step(ctx, in->n);
    }
    if (rc == GE_OK)
        rc = io_rd_err(in->r);
    if (in->n > 0) {
        end = rec_bulk_flush(in->bulk);
        rc = rc == GE_OK ? end : rc;
        /* After an error the last ones may not have been added. */
        while (in->n > 0 && pl_find(rec_of(in->d), in->first + in->n - 1U) ==
               REC_NONE)
            in->n--;
    }
    return rc == GE_OK && !found ? GE_FORMAT : rc;
}

int pl_ical_read(Doc *d, IoRd *r, u16 *added, RecStepFn step, void *ctx)
{
    In *in = (In *)mem_pcalloc(sizeof *in);
    int rc, rc2;

    *added = 0;
    if (in == NULL)
        return GE_NOMEM;
    in->r = r;
    in->d = d;
    pl_map(&in->m, rec_of(d));
    in->room = (char *)mem_palloc(LINE_BYTES);
    in->val = (char *)mem_palloc(VALUE + 1);
    in->note = (char *)mem_palloc(VALUE + 1);
    in->uid = mem_alloc(4);
    in->parent = mem_alloc(4);
    in->link = mem_alloc(4);
    rc = GE_OK;
    if (in->room == NULL || in->val == NULL || in->note == NULL ||
        in->uid == 0 || in->parent == 0 || in->link == 0)
        rc = GE_NOMEM;
    if (rc == GE_OK)
        rc = rec_draft_new(&in->draft, rec_of(d), REC_NONE);
    if (rc == GE_OK)
        rc = rec_bulk_new(&in->bulk, d);
    if (rc == GE_OK) {
        in->last = pl_last_pos(rec_of(d), &in->m);
        rc = in->last > 2000000000L ? GE_TOOBIG : read_all(in, step, ctx);
    }
    rec_bulk_free(in->bulk);            /* it is 8 KB */
    rec_draft_free(in->draft);
    *added = in->n;
    if (in->n > 0) {                    /* also what came before an error */
        rc2 = resolve(in);
        rc = rc == GE_OK ? rc2 : rc;
    }
    mem_free(in->link);
    mem_free(in->parent);
    mem_free(in->uid);
    mem_pfree(in->note);
    mem_pfree(in->val);
    mem_pfree(in->room);
    mem_pfree(in);
    return rc;
}

/* ================= writing ================= */

typedef struct Out {
    IoWr *w;
    const RecSet *s;
    PlMap m;
    u8 at[REC_FIELDS];          /* which of our fields a column is */
    u16 col;                    /* bytes in line */
    char line[FOLD_AT + 1];
    char from[24];              /* the end of UIDs: of this plan */
    char stamp[20];             /* now, in UTC */
    char *buf;                  /* REC_TEXT_MAX + 1 bytes */
    u8 *rec;                    /* REC_SIZE_MAX: the task being written, */
    const u8 *p[PF_COUNT];      /* and its fields there */
    u16 n[PF_COUNT];
} Out;

/* The line goes out; the next one begins with s. */
static void end_with(Out *o, const char *s)
{
    char *p = o->line + o->col;

    p[0] = '\r';
    p[1] = '\n';
    io_write(o->w, o->line, (u16)(o->col + 2));
    for (o->col = 0; *s; s++)
        o->line[o->col++] = *s;
}

static void end(Out *o)
{
    end_with(o, "");
}

/* A byte of UTF-8; lines are folded, but not inside a character. */
static void put_byte(Out *o, int c)
{
    if (o->col >= FOLD_AT - 2 && (c & 0xC0) != 0x80)
        end_with(o, " ");
    o->line[o->col++] = (char)c;
}

/* A character above 127. */
static void put_high(Out *o, u8 c)
{
    u8 b[3];
    const int n = ch_put_utf8(b, c);
    int i;

    for (i = 0; i < n; i++)
        put_byte(o, b[i]);
}

/* n bytes that are characters of their own. */
static void put_run(Out *o, const char *s, u16 n)
{
    u16 k;

    while (n > 0) {
        if (o->col >= FOLD_AT - 2)
            end_with(o, " ");
        k = (u16)(FOLD_AT - 2 - o->col);
        k = GUS_MIN(k, n);
        memcpy(o->line + o->col, s, k);
        o->col = (u16)(o->col + k);
        s += k;
        n = (u16)(n - k);
    }
}

static void put_raw(Out *o, const char *s)
{
    put_run(o, s, (u16)strlen(s));
}

static void put_line(Out *o, const char *name, const char *value)
{
    put_raw(o, name);
    put_raw(o, value);
    end(o);
}

/* A tag like {u+0141} goes out as the character. Returns 0 if *s is at none. */
static int put_tag(Out *o, const char **s)
{
    u8 b[4];
    const int n = **s == '{' ? ch_tag_utf8(s, b) : 0;
    int i;

    for (i = 0; i < n; i++)
        put_byte(o, b[i]);
    return n;
}

/* What has a meaning in values escaped. commas: they separate values and
 * stay. */
static void put_text(Out *o, const char *s, int commas)
{
    for (; *s; s++) {
        if (*s == '\\' || *s == ';' || (*s == ',' && !commas))
            put_byte(o, '\\');
        if (*s == '\n') {
            put_byte(o, '\\');
            put_byte(o, 'n');
        } else if ((u8)*s >= 0x80) {
            put_high(o, (u8)*s);
        } else if (!put_tag(o, &s)) {
            put_byte(o, *s);
        }
    }
}

/* Copies a task and finds its fields. */
static void split(Out *o, RecNo no)
{
    const u8 *p, *q, *stop;
    u16 n;
    MemH h;
    int col, f;

    p = rec_lock(o->s, no, &n, &h);
    memcpy(o->rec, p, n);
    mem_unlock(h);
    memset(o->n, 0, sizeof o->n);
    for (p = o->rec, stop = p + n, col = 0; p < stop && col < REC_FIELDS;
         col++, p++) {
        for (q = p; p < stop && *p != '\t'; p++)
            ;
        f = o->at[col];
        if (f < PF_COUNT) {
            o->p[f] = q;
            o->n[f] = (u16)(p - q);
        }
    }
}

/* Whether a field can be written as it is stored. */
static int is_plain(const u8 *p, u16 n, int commas)
{
    for (; n > 0; n--, p++)
        if ((u8)(*p - ' ') >= 0x5F || *p == '\\' || *p == ';' || *p == '{' ||
            (*p == ',' && !commas))
            return 0;
    return 1;
}

static void put_field(Out *o, const char *name, RecNo no, int f, int commas)
{
    if (o->n[f] == 0)
        return;
    put_raw(o, name);
    if (is_plain(o->p[f], o->n[f], commas)) {
        put_run(o, (const char *)o->p[f], o->n[f]);
    } else {
        rec_get(o->s, no, o->m.f[f], o->buf, REC_TEXT_MAX + 1);
        put_text(o, o->buf, commas);
    }
    end(o);
}

static void put_day(Out *o, const char *name, i32 day)
{
    char buf[12];

    gus_date_text(buf, day);
    put_raw(o, name);
    put_run(o, buf, 4);                 /* without the '-' */
    put_run(o, buf + 5, 2);
    put_raw(o, buf + 8);
    end(o);
}

/* 20261229T130500Z */
static void utc_text(char *buf, u16 size, u32 t)
{
    GusDate d;

    gus_date_from_time(t, &d);
    gus_fmt(buf, size, "%04d%02d%02dT%02d%02d%02dZ", (int)d.year, (int)d.month,
            (int)d.day, (int)d.hour, (int)d.min, (int)d.sec);
}

static void put_uid(Out *o, const char *name, u32 id)
{
    char buf[12];

    gus_utoa(id, buf);
    put_raw(o, name);
    put_line(o, buf, o->from);
}

static void write_rule(Out *o, RecNo no, i32 day)
{
    static const u8 freq[] = { GUS_REP_DAILY, GUS_REP_WEEKLY, GUS_REP_WEEKLY,
                               GUS_REP_MONTHLY, GUS_REP_YEARLY };
    i32 rule, every = 1, until;
    char buf[160];
    int y, m, d, i;
    GusRep r;

    if (!rec_get_num(o->s, no, o->m.f[PF_REPEAT], &rule) || rule > PL_YEARLY)
        return;
    (void)rec_get_num(o->s, no, o->m.f[PF_EVERY], &every);
    until = pl_date(o->s, &o->m, no, PF_UNTIL);
    memset(&r, 0, sizeof r);
    r.freq = freq[rule];
    r.week = 1;
    r.every = (u16)(rule == PL_WEEKDAYS ? 1 : GUS_MIN(GUS_MAX(every, 1),
                                                      1000));
    r.until = until != PLAN_NO_DATE ? until : GUS_DAY_NONE;
    if (rule == PL_WEEKDAYS)
        for (i = 1; i <= 5; i++)
            r.days[i] = GUS_REP_EACH;
    gus_civil_from_days(day, &y, &m, &d);
    if (rule >= PL_MONTHLY && d > 28 && (rule == PL_MONTHLY || m == 2)) {
        /* On the 31st, or what is the last day before it. */
        for (i = 28; i <= d; i++)
            r.mdays |= (u32)1 << i;
        r.pos = -1;
        if (rule == PL_YEARLY)
            r.months = 1U << 2;
    }
    (void)gus_rep_text(&r, buf, sizeof buf);
    put_line(o, "RRULE:", buf);
}

static void write_status(Out *o, RecNo no)
{
    static const char *const status[] = {
        "NEEDS-ACTION", "IN-PROCESS", "IN-PROCESS", "COMPLETED"
    };
    int k = GUS_MIN(pl_status(o->s, &o->m, no), PL_DONE);
    i32 day = k == PL_DONE && o->n[PF_DONE] > 0
        ? pl_date(o->s, &o->m, no, PF_DONE) : PLAN_NO_DATE;
    char buf[20];
    u32 t;

    put_line(o, "STATUS:", status[k]);
    if (k == PL_WAITING)
        io_puts(o->w, "X-GUS-STATUS:WAITING\r\n");
    if (day != PLAN_NO_DATE && day > 0) {
        /* Noon here: noon in Greenwich is tomorrow in Auckland. */
        t = (u32)day * 86400UL + 43200UL;
        t -= (u32)os_tz_offset(t);
        utc_text(buf, sizeof buf, t);
        put_line(o, "COMPLETED:", buf);
    }
    k = pl_prio(o->s, &o->m, no);
    if (k != PL_NORMAL)
        put_line(o, "PRIORITY:", k == PL_HIGH ? "1" : "9");
}

static void write_alarm(Out *o, RecNo no)
{
    char buf[20];
    i32 at;
    u32 t;

    if (o->n[PF_REMIND] == 0)
        return;
    at = pl_date(o->s, &o->m, no, PF_REMIND);
    if (at == PLAN_NO_DATE || at <= 1440)
        return;
    t = (u32)at * 60;
    t -= (u32)os_tz_offset(t - (u32)os_tz_offset(t));
    utc_text(buf, sizeof buf, t);
    io_puts(o->w, "BEGIN:VALARM\r\nACTION:DISPLAY\r\n");
    put_field(o, "DESCRIPTION:", no, PF_TITLE, 0);
    put_line(o, "TRIGGER;VALUE=DATE-TIME:", buf);
    io_puts(o->w, "END:VALARM\r\n");
}

/* parent: the id of the task it belongs to, or 0. */
static void write_todo(Out *o, RecNo no, u32 parent)
{
    i32 start = pl_date(o->s, &o->m, no, PF_START);
    i32 due = pl_date(o->s, &o->m, no, PF_DUE);
    char list[120];
    u32 id;
    int i, repeats;

    split(o, no);
    repeats = o->n[PF_REPEAT] > 0;
    io_puts(o->w, "BEGIN:VTODO\r\n");
    put_uid(o, "UID:", rec_id(o->s, no));
    put_line(o, "DTSTAMP:", o->stamp);
    put_field(o, "SUMMARY:", no, PF_TITLE, 0);
    if (start == PLAN_NO_DATE && repeats)
        start = due;
    if (start != PLAN_NO_DATE)
        put_day(o, "DTSTART;VALUE=DATE:", start);
    if (due != PLAN_NO_DATE)
        put_day(o, "DUE;VALUE=DATE:", due);
    if (repeats && start != PLAN_NO_DATE)
        write_rule(o, no, start);
    write_status(o, no);
    put_field(o, "CATEGORIES:", no, PF_TAGS, 1);
    put_field(o, "X-GUS-LIST:", no, PF_LIST, 0);
    put_field(o, "X-GUS-SOURCE:", no, PF_SOURCE, 0);
    put_field(o, "DESCRIPTION:", no, PF_NOTE, 0);
    if (parent != 0)
        put_uid(o, "RELATED-TO;RELTYPE=PARENT:", parent);
    list[0] = 0;
    if (o->n[PF_AFTER] > 0)
        rec_get(o->s, no, o->m.f[PF_AFTER], list, sizeof list);
    for (i = 0; (id = pl_after(list, i)) != 0; i++)
        put_uid(o, "RELATED-TO;RELTYPE=DEPENDS-ON:", id);
    write_alarm(o, no);
    io_puts(o->w, "END:VTODO\r\n");
}

/* The parents of all tasks, by record number: one walk of the outline. */
static u16 *parents(const RecView *tree, const PlMap *m)
{
    const RecSet *s = rec_view_set(tree);
    u16 *up;
    u16 above[100], row, top = 0;       /* the last task of each level */
    int level, i, was = -1;
    RecNo no;

    for (row = 0; row < rec_view_count(tree); row++) {
        no = rec_view_at(tree, row);
        top = GUS_MAX(top, no + 1U);
    }
    up = (u16 *)mem_palloc((u16)(2 * top + 2));
    if (up == NULL)
        return NULL;
    memset(up, 0xFF, (u16)(2 * top + 2));
    for (row = 0; row < rec_view_count(tree); row++) {
        no = rec_view_at(tree, row);
        level = pl_level(s, m, no);
        for (i = was + 1; i < level; i++)
            above[i] = REC_NONE;        /* a level that was left out */
        for (i = level - 1; i >= 0 && above[i] == REC_NONE; i--)
            ;
        up[no] = i >= 0 ? above[i] : REC_NONE;
        above[level] = no;
        was = level;
    }
    return up;
}

int pl_ical_write(Doc *d, RecView *const *v, int n, IoWr *w)
{
    RecSet *s = rec_of(d);
    char user[41];
    RecView *tree;
    static Out o;
    u16 *up, row;
    RecNo no;
    int i, rc = rec_view_new(&tree, s, NULL);

    if (rc != GE_OK)
        return rc;
    rec_view_finish(tree);
    memset(&o, 0, sizeof o);
    o.w = w;
    o.s = s;
    pl_map(&o.m, s);
    if (os_user_name(user, sizeof user) != GE_OK)
        user[0] = 0;
    /* The same task has the same UID in the next file, one of another plan
     * a different one. */
    gus_fmt(o.from, sizeof o.from, "-%lx@plan.gus",
            (unsigned long)(hash_of(user) ^
                            hash_of(os_path_base(doc_path(d)))));
    memset(o.at, 0xFF, sizeof o.at);
    for (i = 0; i < PF_COUNT; i++)
        if (o.m.f[i] < REC_FIELDS)
            o.at[o.m.f[i]] = (u8)i;
    utc_text(o.stamp, sizeof o.stamp, pl_clock());
    o.buf = (char *)mem_palloc(REC_TEXT_MAX + 1);
    o.rec = (u8 *)mem_palloc(REC_SIZE_MAX);
    up = parents(tree, &o.m);
    if (o.buf == NULL || o.rec == NULL || up == NULL) {
        rc = GE_NOMEM;
    } else {
        io_puts(w, "BEGIN:VCALENDAR\r\nVERSION:2.0\r\n"
                "PRODID:-//GUS//Plan//EN\r\n");
        for (i = 0; i < n; i++)
            for (row = 0; row < rec_view_count(v[i]) && w->err == GE_OK;
                 row++) {
                no = rec_view_at(v[i], row);
                write_todo(&o, no, up[no] != REC_NONE ? rec_id(s, up[no])
                           : 0);
            }
        io_puts(w, "END:VCALENDAR\r\n");
        rc = io_wr_err(w);
    }
    mem_pfree(up);
    mem_pfree(o.rec);
    mem_pfree(o.buf);
    rec_view_free(tree);
    return rc;
}
