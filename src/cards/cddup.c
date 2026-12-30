/* cddup.c -- finding contacts that are in the book twice, and making one of
 * two (CD-6). */
#include "cd_int.h"
#include "gusres.h"
#include "tui_dlg.h"
#include <string.h>

/* ================= what makes two alike ================= */

typedef struct Mark {           /* one thing of one contact */
    u32 hash;
    u16 no;                     /* its RecNo */
    u16 zero;
} Mark;
#define MARKS 3000              /* in memory at once: 24 KB */
#define PHONES 4

static u32 more(u32 h, int c)
{
    return (h ^ (u32)c) * 16777619UL;
}

/* Small letters, and those of Latin-1 without their accents. */
static int plain(int c)
{
    static const char from_c0[] = "aaaaaaaceeeeiiiidnooooo ouuuuypsaaaaaaaceeee"
        "iiiidnooooo ouuuuypy";

    c &= 0xFF;
    return c >= 0xC0 ? from_c0[c - 0xC0] : gus_tolower(c);
}

/* The words of a text, in whatever order; single letters do not count. */
static u32 words(const char *s)
{
    u32 sum = 0, h;
    int n, c;

    while (*s) {
        for (h = 2166136261UL, n = 0; *s; s++) {
            c = plain((u8)*s);
            if (!gus_isalnum(c))
                break;
            h = more(h, c);
            n++;
        }
        if (n > 1)
            sum += h | 1;
        s += *s != 0;
    }
    return sum;
}

/* Hash i of a contact: 0 the name, 1 the address for mail, then telephone
 * numbers. 0: it has none. */
static u32 mark(const RecSet *s, const CdMap *m, RecNo no, int i)
{
    static const u8 phones[PHONES] = { CF_PHONE, CF_HOME, CF_MOBILE, CF_FAX };
    char buf[120];
    const char *p;
    u32 h = 2166136261UL;
    int n = 0;

    if (i == 0) {
        cd_name(s, m, no, buf, sizeof buf);
        return words(buf);
    }
    if (i == 1) {
        rec_get(s, no, m->f[CF_EMAIL], buf, sizeof buf);
        for (p = buf; *p; p++)
            if (*p != ' ')
                h = more(h, gus_tolower((u8)*p));
        return buf[0] ? h ^ 0x5555UL : 0;
    }
    rec_get(s, no, m->f[phones[i - 2]], buf, sizeof buf);
    /* The last digits: +44 20 and 020 are the same. */
    for (p = buf + strlen(buf); p > buf && n < 8; )
        if (gus_isdigit((u8)*--p)) {
            h = more(h, *p);
            n++;
        }
    return n >= 6 ? h ^ 0xAAAAUL : 0;
}

static int by_hash(const void *a, const void *b)
{
    const Mark *x = (const Mark *)a, *y = (const Mark *)b;

    return x->hash != y->hash ? (x->hash < y->hash ? -1 : 1)
        : x->no < y->no ? -1 : x->no > y->no;
}

/* ================= finding ================= */

typedef struct Search {
    const RecSet *s;
    CdMap map;
    CdPair *out;
    u16 max, n;
    char *differ;               /* the property, "3-7 5-9" */
} Search;

/* Whether the user has said that they are two people. */
static int told(const Search *q, u32 a, u32 b)
{
    const char *p = q->differ;
    i32 x, y;
    int k;

    while (p != NULL && *p) {
        k = gus_atoi(p, &x);
        if (k == 0 || p[k] != '-')
            return 0;
        p += k + 1;
        p += gus_atoi(p, &y);
        if ((u32)x == a && (u32)y == b)
            return 1;
        p += *p == ' ';
    }
    return 0;
}

static void add_pair(Search *q, u32 a, u32 b)
{
    u16 i;

    if (a > b) {
        const u32 t = a;

        a = b;
        b = t;
    }
    for (i = 0; i < q->n; i++)
        if (q->out[i].a == a && q->out[i].b == b)
            return;
    if (a != b && q->n < q->max && !told(q, a, b)) {
        q->out[q->n].a = a;
        q->out[q->n].b = b;
        q->n++;
    }
}

/* Those with the same hash, each with the first of them. */
static void take_runs(Search *q, Mark *m, u16 n)
{
    u16 i, first = 0;

    gus_sort(m, n, sizeof *m, by_hash);
    for (i = 1; i < n; i++)
        if (m[i].hash != m[first].hash)
            first = i;
        else if (m[i].no != m[first].no)
            add_pair(q, rec_id(q->s, m[first].no), rec_id(q->s, m[i].no));
}

/* The hashes that begin with the `bits` bits of `part`. Returns how many there
 * are, MARKS + 1 if that is more than there is room for, or an error. */
static int gather(const Search *q, Mark *m, int bits, u32 part,
                  int (*step)(u16), u16 done, u16 share)
{
    const u16 all = GUS_MAX(rec_count(q->s), 1);
    RecNo no = REC_NONE;
    u16 n = 0, seen = 0;
    u32 h;
    int i;

    while ((no = rec_next(q->s, no)) != REC_NONE) {
        if ((++seen & 15) == 0 && step != NULL &&
            step((u16)(done + (u32)seen * share / all)) != GE_OK)
            return GE_CANCEL;
        if (cd_is_group(q->s, &q->map, no))
            continue;
        for (i = 0; i < 2 + PHONES; i++) {
            h = mark(q->s, &q->map, no, i);
            if (h == 0 || (bits > 0 && h >> (32 - bits) != part))
                continue;
            if (n == MARKS)
                return MARKS + 1;
            m[n].hash = h;
            m[n].no = no;
            m[n++].zero = 0;
        }
    }
    return (int)n;
}

int cd_dup_find(const RecSet *s, CdPair *out, u16 max, u16 *n,
                int (*step)(u16 permille))
{
    Search q;
    Mark *m = (Mark *)mem_palloc(MARKS * sizeof *m);
    u32 part;
    u16 all = rec_count(s);
    int bits = 0, got, rc = GE_OK;

    memset(&q, 0, sizeof q);
    q.s = s;
    q.out = out;
    q.max = max;
    q.differ = (char *)mem_palloc(REC_TEXT_MAX + 1);
    *n = 0;
    if (m == NULL || q.differ == NULL)
        rc = GE_NOMEM;
    if (rc == GE_OK) {
        cd_map(&q.map, s);
        rec_prop(s, "different", q.differ, REC_TEXT_MAX + 1);
        /* A large book is gone through several times, each time for a part of
         * the hashes; a part that is too large is halved. */
        while (all > MARKS / 3) {
            all /= 2;
            bits++;
        }
    }
    for (part = 0; rc == GE_OK && part < (u32)1 << bits; ) {
        const u16 share = (u16)(1000 >> bits);

        got = gather(&q, m, bits, part, step, (u16)(part * share), share);
        if (got == MARKS + 1 && bits < 9) {
            bits++;
            part *= 2;
            continue;
        }
        if (got < 0)
            rc = got;
        else
            take_runs(&q, m, (u16)GUS_MIN(got, MARKS));
        part++;
    }
    *n = q.n;
    mem_pfree(q.differ);
    mem_pfree(m);
    return rc;
}

int cd_dup_differ(Doc *d, u32 a, u32 b)
{
    char *text = (char *)mem_palloc(REC_TEXT_MAX + 1), *p;
    u16 n;
    int rc;

    if (text == NULL)
        return GE_NOMEM;
    rec_prop(rec_of(d), "different", text, REC_TEXT_MAX + 1);
    n = (u16)strlen(text);
    if (n + 26U > REC_TEXT_MAX) {
        /* The oldest go. */
        p = strchr(text + 200, ' ');
        if (p != NULL)
            memmove(text, p + 1, strlen(p + 1) + 1);
        n = (u16)strlen(text);
    }
    gus_fmt(text + n, (u16)(REC_TEXT_MAX + 1 - n), n ? " %lu-%lu" : "%lu-%lu",
            (unsigned long)a, (unsigned long)b);
    rc = rec_prop_set(d, "different", text, 0);
    mem_pfree(text);
    return rc;
}

/* ================= merging ================= */

u8 cd_dup_proposal(const RecSet *s, RecNo a, RecNo b, int field)
{
    const int type = rec_field_info(s, field)->type;
    char x[120], y[120];
    u16 n = rec_get(s, a, field, x, sizeof x);
    u16 k = rec_get(s, b, field, y, sizeof y);

    if (k == 0 || n == 0)
        return n == 0 && k > 0 ? CD_TAKE_B : CD_TAKE_A;
    if (n == k && gus_stricmp(x, y) == 0)
        return CD_TAKE_A;
    /* Of what can have several values nothing is lost without being asked. */
    return type == REC_T_MEMO || type == REC_T_TAGS || type == REC_T_TEXT
        ? CD_TAKE_BOTH : CD_TAKE_A;
}

/* Adds the tags of `more` that are not in text. */
static void add_tags(char *text, const char *tags)
{
    char one[60];
    const char *p;
    u16 n, k;

    while (*tags) {
        for (n = 0; tags[n] && tags[n] != ','; n++)
            ;
        k = (u16)GUS_MIN(n, sizeof one - 1);
        memcpy(one, tags, k);
        one[k] = 0;
        for (p = text; *p; p += *p == ',') {
            if (gus_strnicmp(p, one, k) == 0 && (p[k] == ',' || p[k] == 0))
                break;
            while (*p && *p != ',')
                p++;
        }
        if (*p == 0 && k > 0 && strlen(text) + k + 2 <= REC_TEXT_MAX) {
            if (*text)
                gus_strlcat(text, ",", REC_TEXT_MAX + 1);
            gus_strlcat(text, one, REC_TEXT_MAX + 1);
        }
        tags += n;
        tags += *tags == ',';
    }
}

/* Adds a line "Label: value" to the notes in the draft. */
static int to_notes(RecDraft *r, const CdMap *m, const char *label,
                    const char *value, char *buf)
{
    u16 n = rec_draft_get(r, m->f[CF_NOTE], buf, REC_TEXT_MAX + 1);

    if (n + strlen(label) + strlen(value) + 4 > REC_TEXT_MAX)
        return GE_TOOBIG;
    gus_fmt(buf + n, (u16)(REC_TEXT_MAX + 1 - n), *label ? "%s%s: %s"
            : "%s%s%s", n ? "\n" : "", label, value);
    return rec_draft_set(r, m->f[CF_NOTE], buf);
}

/* Puts what b has into the draft of a. x and y: REC_TEXT_MAX + 1 bytes. */
static int take_fields(RecDraft *r, const CdMap *m, RecNo b, const u8 *how,
                       char *x, char *y)
{
    const RecSet *s = r->set;
    int f, rc = GE_OK, pass;

    /* The notes last: fields add to them. */
    for (pass = 0; pass < 2 && rc == GE_OK; pass++)
        for (f = 0; f < rec_field_count(s) && rc == GE_OK; f++) {
            const RecField *info = rec_field_info(s, f);

            if ((f == m->f[CF_NOTE]) != pass || how[f] == CD_TAKE_A ||
                f == m->f[CF_KIND] || f == m->f[CF_MEMBERS])
                continue;
            if (rec_get(s, b, f, y, REC_TEXT_MAX + 1) == 0 &&
                how[f] == CD_TAKE_BOTH)
                continue;
            if (how[f] == CD_TAKE_B && pass == 0) {
                rc = rec_draft_set(r, f, y);
            } else if (how[f] == CD_TAKE_B) {
                /* What pass 0 added stays behind the notes of b. */
                const u16 old = rec_get(s, rec_find(s, r->id), f, NULL, 0);

                rec_draft_get(r, f, x, REC_TEXT_MAX + 1);
                rc = rec_draft_set(r, f, y);
                if (rc == GE_OK && x[old])
                    rc = to_notes(r, m, "", x + old + (old && x[old] == '\n'),
                                  y);
            } else if (info->type == REC_T_TAGS) {
                rec_draft_get(r, f, x, REC_TEXT_MAX + 1);
                add_tags(x, y);
                rc = rec_draft_set(r, f, x);
            } else if (rec_draft_get(r, f, NULL, 0) == 0) {
                rc = rec_draft_set(r, f, y);
            } else if (rec_draft_get(r, f, x, REC_TEXT_MAX + 1),
                       strcmp(x, y) != 0) {
                rc = to_notes(r, m, pass ? "" : info->label, y, x);
            }
        }
    return rc;
}

/* Groups with b get a. */
static int in_groups(Doc *d, const CdMap *m, u32 a, u32 b, char *buf)
{
    const RecSet *s = rec_of(d);
    u32 *id = (u32 *)mem_palloc(CD_MEMBERS * sizeof(u32));
    RecNo no = REC_NONE;
    u16 n, i, k;
    int rc = id != NULL ? GE_OK : GE_NOMEM, has, hit;

    while (rc == GE_OK && (no = rec_next(s, no)) != REC_NONE) {
        if (!cd_is_group(s, m, no))
            continue;
        rec_get(s, no, m->f[CF_MEMBERS], buf, REC_TEXT_MAX + 1);
        n = cd_ids(buf, id, CD_MEMBERS);
        for (i = 0, has = hit = 0; i < n; i++) {
            has |= id[i] == a;
            hit |= id[i] == b;
        }
        if (!hit)
            continue;
        for (i = k = 0; i < n; i++) {
            if (id[i] == b && has)
                continue;
            id[k++] = id[i] == b ? a : id[i];
        }
        cd_ids_text(id, k, buf, REC_TEXT_MAX + 1);
        rc = rec_set(d, rec_id(s, no), m->f[CF_MEMBERS], buf, DOC_JOIN);
    }
    mem_pfree(id);
    return rc;
}

int cd_dup_merge(Doc *d, u32 a, u32 b, const u8 *how)
{
    const RecSet *s = rec_of(d);
    const RecNo x = rec_find(s, a), y = rec_find(s, b);
    char *buf = (char *)mem_palloc(REC_TEXT_MAX + 1);
    char *buf2 = (char *)mem_palloc(REC_TEXT_MAX + 1);
    RecDraft *r = NULL;
    CdMap m;
    int rc = x == REC_NONE || y == REC_NONE ? GE_NOTFOUND
        : buf != NULL && buf2 != NULL ? rec_draft_new(&r, s, x) : GE_NOMEM;

    if (rc == GE_OK) {
        cd_map(&m, s);
        rc = take_fields(r, &m, y, how, buf, buf2);
        doc_undo_break(d);
        if (rc == GE_OK)
            rc = rec_draft_commit(d, r, DOC_JOIN, NULL);
        rec_draft_free(r);
        if (rc == GE_OK)
            rc = in_groups(d, &m, a, b, buf);
        if (rc == GE_OK)
            rc = rec_delete(d, b, DOC_JOIN);
        doc_undo_break(d);
    }
    mem_pfree(buf);
    mem_pfree(buf2);
    return rc;
}

/* ================= the dialog ================= */

#define COL 26                  /* cells of a value */

typedef struct Merge {
    CdWin *w;
    RecNo a, b;
    u8 how[REC_FIELDS];
    u8 row[REC_FIELDS];         /* the fields shown: those that are not empty
                                 * in both */
    u16 rows;
} Merge;

static void value(const RecSet *s, RecNo no, int f, char *buf)
{
    char *p;

    rec_get(s, no, f, buf, COL + 1);
    for (p = buf; *p; p++)
        if ((u8)*p < ' ')
            *p = ' ';
}

/* "Phone      *020 7946 0001       020 7946 0002": * is what is kept. */
static void merge_row(void *ctx, u16 row, char *buf, u16 size)
{
    const Merge *g = (const Merge *)ctx;
    const RecSet *s = g->w->book->set;
    const int f = g->row[row], how = g->how[f];
    char x[COL + 1], y[COL + 1], label[12];

    value(s, g->a, f, x);
    value(s, g->b, f, y);
    gus_strlcpy(label, rec_field_info(s, f)->label, sizeof label);
    gus_fmt(buf, size, "%-11s %c%-26s %c%s", label,
            how != CD_TAKE_B ? '*' : ' ', x, how != CD_TAKE_A ? '*' : ' ', y);
}

static int merge_proc(TuiDlg *d, int msg, int id, void *ctx)
{
    Merge *g = (Merge *)ctx;
    u16 sel;

    if (msg == TUI_DM_INIT)
        tui_dlg_list(d, ID_CD_MRG_LIST, g->rows, merge_row, g);
    if ((msg == TUI_DM_ACTIVATE && id == ID_CD_MRG_LIST) ||
        (msg == TUI_DM_BUTTON && id == ID_CD_MRG_SWITCH)) {
        sel = tui_dlg_get_sel(d, ID_CD_MRG_LIST);
        if (sel < g->rows) {
            u8 *how = &g->how[g->row[sel]];

            *how = (u8)((*how + 1) % 3);
            tui_dlg_refresh(d, ID_CD_MRG_LIST);
        }
        return 1;
    }
    if (msg == TUI_DM_BUTTON &&
        (id == ID_CD_MRG_DIFFER || id == ID_CD_MRG_SKIP)) {
        tui_dlg_end(d, id);
        return 1;
    }
    return 0;
}

/* Shows a pair; returns the button. */
static int ask(Merge *g, u16 i, u16 n)
{
    const RecSet *s = g->w->book->set;
    char title[60];
    TuiDlg *d;
    int f, id;

    g->rows = 0;
    for (f = 0; f < rec_field_count(s) && f < REC_FIELDS; f++) {
        g->how[f] = cd_dup_proposal(s, g->a, g->b, f);
        if (!rec_hidden(rec_field_info(s, f)) &&
            (rec_get(s, g->a, f, NULL, 0) > 0 ||
             rec_get(s, g->b, f, NULL, 0) > 0))
            g->row[g->rows++] = (u8)f;
    }
    d = tui_dlg_create(DLG_CD_MERGE, merge_proc, g);
    if (d == NULL)
        return IDCANCEL;
    gus_fmt(title, sizeof title, tui_str(STR_CD_MERGE), (unsigned)(i + 1),
            (unsigned)n);
    tui_dlg_title(d, title);
    id = tui_dlg_run(d);
    tui_dlg_free(d);
    return id;
}

void cd_dup_dialog(CdWin *w)
{
    CdPair *pair = (CdPair *)mem_palloc(CD_PAIRS * sizeof *pair);
    const char *topic = tui_help_context("cards.merge");
    Merge *g = (Merge *)mem_pcalloc(sizeof *g);
    u16 n = 0, i, done = 0;
    int rc = GE_OK, id = IDOK;

    if (pair == NULL || g == NULL) {
        rc = GE_NOMEM;
    } else if (doc_read_only(w->book->doc)) {
        rc = GE_PERM;
    } else {
        tui_progress_begin(tui_str(STR_CD_DUPS), tui_str(STR_CD_COMPARING));
        rc = cd_dup_find(w->book->set, pair, CD_PAIRS, &n,
                         tui_progress_update);
        tui_progress_end();
        g->w = w;
    }
    for (i = 0; rc == GE_OK && i < n && id != IDCANCEL; i++) {
        g->a = rec_find(w->book->set, pair[i].a);
        g->b = rec_find(w->book->set, pair[i].b);
        if (g->a == REC_NONE || g->b == REC_NONE)
            continue;                   /* merged with another */
        id = ask(g, i, n);
        if (id == IDOK) {
            rc = cd_dup_merge(w->book->doc, pair[i].a, pair[i].b, g->how);
            done = (u16)(done + (rc == GE_OK));
        } else if (id == ID_CD_MRG_DIFFER) {
            rc = cd_dup_differ(w->book->doc, pair[i].a, pair[i].b);
        }
    }
    tui_help_context(topic);
    mem_pfree(g);
    mem_pfree(pair);
    if (rc != GE_CANCEL && rec_book_did(w->book, rc) == GE_OK)
        tui_status_msgf(tui_str(n == 0 ? STR_CD_NO_DUPS : STR_CD_MERGED),
                        (unsigned)done);
}
