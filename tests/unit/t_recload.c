/* t_recload.c -- files read in small pieces and looked through late, against
 * the same files read at once; errors that show late; saving in runs. */
#include "t_rec.h"

#define HEAD "%gus rec 1\n" TR_SCHEMA "\n%next 5\n%rev 1\n"
#ifdef GUS_HOST
#define FILES 400
#else
#define FILES 25
#endif
#define SIZE 12000U

static char text[SIZE + 200];
static u8 out[2][SIZE + 9000];

static u16 put(u16 n, const char *s)
{
    u16 k = (u16)strlen(s);

    memcpy(text + n, s, k + 1);
    return (u16)(n + k);
}

/* A file of random lines: in order or not, ids there twice or missing, lines
 * nobody knows, no end of the last line. */
static u16 make(int crlf, int neat)
{
    static const char *const odd[] = { "&what\n", "\n", "@\tNo Id\n",
        "@0\tZero\n", "@x\tX\n", "@99999999999\tBig\n", "@7\n",
        "@3\t\t\t5\n" };
    static char line[160];
    u16 n = put(0, HEAD), lines = (u16)(1 + tr_rand(90)), i, k;
    char *p;

    for (i = 0; i < lines && n < SIZE - 400; i++) {
        if (!neat && tr_rand(6) == 0) {
            n = put(n, odd[tr_rand(GUS_COUNT(odd))]);
            continue;
        }
        gus_fmt(line, sizeof line, "@%u\t%c%c\t", neat ? i + 1
                : 1 + tr_rand(120), neat ? 'a' + i / 26 : 'a' + tr_rand(4),
                neat ? 'a' + i % 26 : 'A' + tr_rand(4));
        p = line + strlen(line);
        for (k = tr_rand(100); k > 0; k--)
            *p++ = (char)(tr_rand(9) ? 'a' + tr_rand(26) : '\t');
        *p++ = '\n';
        *p = 0;
        n = put(n, line);
    }
    if (tr_rand(4) == 0)
        n--;
    text[n] = 0;
    if (crlf) {
        for (i = k = 0; i < n; i++)
            k = (u16)(k + (text[i] == '\n'));
        i = n;
        n = k = (u16)(n + k);
        for (text[k] = 0; i > 0; i--) {
            text[--k] = text[i - 1];
            if (text[k] == '\n')
                text[--k] = '\r';
        }
    }
    return n;
}

static u16 save(void *m, int which, int crlf)
{
    IoWr w;

    io_wr_mem(&w, out[which], sizeof out[0]);
    CHECK_EQ(rec_type_save(m, &w, crlf), GE_OK);
    return w.len;
}

/* The same changes to both. */
static void change(Doc *a, Doc *b)
{
    static char long_one[120];
    RecSet *s = rec_of(a);
    u32 id = 1 + tr_rand(130);
    int f = (int)tr_rand(3), ra, rb;

    memset(long_one, 'q', sizeof long_one - 1);
    switch (tr_rand(4)) {
    case 0:
        ra = rec_delete(a, id, 0);
        rb = rec_delete(b, id, 0);
        break;
    case 1:
        ra = rec_set(a, id, f, long_one, 0);
        rb = rec_set(b, id, f, long_one, 0);
        break;
    case 2:
        CHECK_EQ(tr_add(a, "new", "", 4, 0), tr_add(b, "new", "", 4, 0));
        ra = rb = GE_OK;
        break;
    default:
        ra = doc_undo(a);
        rb = doc_undo(b);
    }
    CHECK_EQ(ra, rb);
    if (tr_rand(5) == 0)
        (void)rec_scan(s, 5);
}

static void write_text(const char *path, u16 n)
{
    OsFile f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);

    CHECK(f >= 0);
    CHECK_EQ(os_write(f, text, n), n);
    os_close(f);
}

static void test_pieces(void)
{
    u16 piece = rec_piece, lazy = rec_lazy, i, n, k, a, b;
    Doc *d[2];
    int crlf, neat, w;

    for (i = 0; i < FILES; i++) {
        crlf = (int)tr_rand(2);
        neat = (int)tr_rand(2);
        n = make(crlf, neat);
        for (w = 0; w < 2; w++) {
            /* One is read as a whole, one in pieces and looked at late. */
            rec_piece = (u16)(w ? 700 + tr_rand(900) : piece);
            rec_lazy = (u16)(w ? 0 : 0xFFFF);
            write_text(w ? "late.grf" : "once.grf", n);
            CHECK_EQ(doc_open(&d[w], &tr_type, w ? "late.grf" : "once.grf", 0,
                              NULL), GE_OK);
        }
        CHECK(rec_of(d[0])->scan == NULL);
        for (k = tr_rand(12); k > 0; k--)
            change(d[1], d[0]);
        for (w = 0; w < 2; w++) {
            a = save(doc_model(d[0]), 0, w);
            b = save(doc_model(d[1]), 1, w);
            CHECK_EQ(a, b);
            CHECK(memcmp(out[0], out[1], a) == 0);
        }
        CHECK_EQ(rec_of(d[0])->lined, rec_of(d[1])->lined);
        /* What is saved by one is the same when it is read again. */
        CHECK_EQ(doc_save(d[1]), GE_OK);
        a = save(doc_model(d[1]), 0, 0);
        doc_close(d[1]);
        CHECK_EQ(doc_open(&d[1], &tr_type, "late.grf", 0, NULL), GE_OK);
        b = save(doc_model(d[1]), 1, 0);
        CHECK_EQ(a, b);
        CHECK(memcmp(out[0], out[1], a) == 0);
        doc_discard(d[0]);
        doc_close(d[1]);
    }
    rec_piece = piece;
    rec_lazy = lazy;
    CHECK_EQ(mem_used(), 0);
}

/* A neat file that is saved without changes stays as it is, byte by byte. */
static void test_same(void)
{
    u16 i, n;
    void *m;
    IoRd r;

    for (i = 0; i < 20; i++) {
        do
            n = make(0, 1);
        while (text[n - 1] != '\n');
        io_rd_mem(&r, (const u8 *)text, n);
        CHECK_EQ(rec_type_load(&m, &r, TR_SCHEMA), GE_OK);
        /* but for the number of the next record */
        ((RecSet *)m)->next = 5;
        CHECK_EQ(save(m, 0, 0), n);
        CHECK(memcmp(out[0], text, n) == 0);
        rec_type_destroy(m);
    }
}

/* Rows that a window was told of. */
static u16 told;

static void on_view(void *ctx, RecView *v, int what, u16 row)
{
    (void)ctx;
    CHECK(what != REC_CH_FROM || row <= told);
    told = rec_view_count(v);
}

/* Views of a file that is being looked through. */
static void test_views(void)
{
    u16 lazy = rec_lazy, n, i, seen = 0;
    RecView *v, *w;
    RecSort by;
    RecFilter f;
    Doc *d;
    RecSet *s;

    do
        n = make(0, 1);
    while (n < 6000);
    write_text("views.grf", n);
    rec_lazy = 0;
    CHECK_EQ(doc_open(&d, &tr_type, "views.grf", 0, NULL), GE_OK);
    s = rec_of(d);
    CHECK(s->scan != NULL);
    memset(&by, 0, sizeof by);
    by.n = 1;
    by.field[0] = F_GIVEN;
    CHECK_EQ(rec_view_new(&v, s, NULL), GE_OK);
    CHECK_EQ(rec_view_new(&w, s, &by), GE_OK);
    /* The first rows are there, and no others by another order. */
    CHECK(rec_view_count(v) >= 32);
    CHECK_EQ(rec_view_count(w), 0);
    CHECK(rec_view_busy(v) && rec_view_busy(w));
    told = rec_view_count(v);
    rec_view_notify(v, on_view, NULL);
    memset(&f, 0, sizeof f);
    rec_filter_add(&f, REC_HAS, REC_ANY, "e");
    CHECK_EQ(rec_view_filter(w, &f), GE_OK);
    while (rec_scan(s, 3)) {
        CHECK(rec_view_count(v) >= seen);
        seen = rec_view_count(v);
        CHECK_EQ(rec_view_count(v), told);
    }
    CHECK_EQ(rec_view_count(v), rec_count(s));
    CHECK(!rec_view_busy(v));
    CHECK(rec_view_busy(w));
    rec_view_finish(w);
    CHECK(rec_view_count(w) > 0);
    for (i = 1; i < rec_view_count(w); i++)
        CHECK(rec_cmp(s, &by, rec_view_at(w, (u16)(i - 1)),
                      rec_view_at(w, i)) < 0);
    for (i = 1; i < rec_view_count(v); i++)
        CHECK(rec_cmp(s, &s->sort, rec_view_at(v, (u16)(i - 1)),
                      rec_view_at(v, i)) < 0);
    rec_view_free(v);
    rec_view_free(w);
    doc_close(d);

    /* A name is found though its line was not looked at. */
    CHECK_EQ(doc_open(&d, &tr_type, "views.grf", 0, NULL), GE_OK);
    s = rec_of(d);
    CHECK_EQ(rec_view_new(&v, s, NULL), GE_OK);
    CHECK(s->scan != NULL);
    n = rec_view_seek(v, "b");
    CHECK_EQ(rec_id(s, rec_view_at(v, n)), 27);
    rec_view_free(v);
    doc_close(d);
    rec_lazy = lazy;
}

/* A file that turns out to be bad after it was opened. */
static void test_late_error(void)
{
    u16 lazy = rec_lazy, n = put(0, HEAD), i;
    OsStat before, after;
    RecView *v;
    Doc *d;
    char line[40];

    for (i = 1; i <= 60; i++) {
        gus_fmt(line, sizeof line, "@%u\tn%02u\n", i, i);
        n = put(n, line);
    }
    n = put(n, "@61\t");
    memset(text + n, 'x', REC_SIZE_MAX + 1);
    n = (u16)(n + REC_SIZE_MAX + 1);
    n = put(n, "\n@62\tz\n");
    write_text("bad.grf", n);
    CHECK_EQ(os_stat("bad.grf", &before), GE_OK);
    rec_lazy = 0xFFFF;
    CHECK_EQ(doc_open(&d, &tr_type, "bad.grf", 0, NULL), GE_TOOBIG);
    rec_lazy = 0;
    CHECK_EQ(doc_open(&d, &tr_type, "bad.grf", 0, NULL), GE_OK);
    CHECK_EQ(rec_view_new(&v, rec_of(d), NULL), GE_OK);
    rec_view_finish(v);
    CHECK(!rec_view_busy(v));
    CHECK_EQ(rec_view_count(v), 60);
    CHECK_EQ(rec_set(d, 3, F_NAME, "no", 0), GE_TOOBIG);
    CHECK_EQ(rec_delete(d, 3, 0), GE_TOOBIG);
    CHECK_EQ(doc_save(d), GE_TOOBIG);
    CHECK_STR(tr_field(rec_of(d), 3, F_NAME), "n03");
    rec_view_free(v);
    doc_discard(d);
    CHECK_EQ(os_stat("bad.grf", &after), GE_OK);
    CHECK_EQ(before.size, after.size);
    rec_lazy = lazy;
}

/* Changes that leave much waste in what was read: it is taken out. */
static void test_waste(void)
{
    u16 lazy = rec_lazy, i, n;
    static char big[1200];
    Doc *d;
    RecSet *s;
    MemH h;
    u16 dead = 0;
    const RecChunk *c;

    rec_lazy = 0;
    n = put(0, HEAD);
    for (i = 1; i <= 10; i++) {
        gus_fmt(big, sizeof big, "@%u\t%c", i, 'a' + i);
        memset(big + strlen(big), 'w', 1100);
        big[1104] = '\n';
        big[1105] = 0;
        n = put(n, big);
    }
    write_text("waste.grf", n);
    CHECK_EQ(doc_open(&d, &tr_type, "waste.grf", 0, NULL), GE_OK);
    s = rec_of(d);
    for (i = 1; i <= 9; i++)
        CHECK_EQ(rec_set(d, i, F_NAME, "s", 0), GE_OK);
    /* Not before new records need room. */
    for (i = 0; i < 120; i++)
        (void)tr_add(d, "a rather long name to fill chunks with", "x", 1, 0);
    for (h = s->chunk; h != 0; ) {
        c = (const RecChunk *)mem_lock(h);
        dead = (u16)(dead + (REC_IS_READ(c) ? c->dead : 0));
        mem_unlock(h);
        h = c->next;
    }
    CHECK_EQ(dead, 0);
    for (i = 1; i <= 9; i++)
        CHECK_STR(tr_field(s, i, F_NAME), "s");
    rec_get(s, rec_find(s, 10), F_NAME, big, sizeof big);
    CHECK(big[0] == 'k' && big[900] == 'w');
    doc_discard(d);
    rec_lazy = lazy;
}

/* What a module that keeps an index uses. */
static void test_look_on(void)
{
    static const u8 fields[] = { 0, 1 };
    const u16 lazy = rec_lazy;
    const u8 *p, *q;
    RecSet *s;
    void *m;
    RecNo top = 0, no;
    u16 n = make(0, 1), len, k;
    char buf[20];
    MemH h;
    IoRd r;
    int rc;

    rec_lazy = 0;
    io_rd_mem(&r, (const u8 *)text, n);
    CHECK_EQ(rec_type_load(&m, &r, TR_SCHEMA), GE_OK);
    rec_lazy = lazy;
    s = (RecSet *)m;
    while ((rc = rec_look_on(s, 1, &top)) == GE_BUSY) {
        if (top > 0)
            CHECK(rec_id(s, (RecNo)(top - 1)) != 0);
        CHECK_EQ(rec_id(s, top), 0);
    }
    CHECK_EQ(rc, GE_OK);
    CHECK_EQ(top, rec_count(s));
    CHECK_EQ(rec_look_on(s, 5, &top), GE_OK);
    for (no = 0; no < top; no++) {
        rec_get(s, no, 0, buf, sizeof buf);
        p = rec_lock(s, no, &len, &h);
        q = rec_col(p, p + len, 0, &k);
        CHECK_EQ(k, strlen(buf));
        CHECK_MEM(q, buf, k);
        mem_unlock(h);
        CHECK(rec_contains(s, no, fields, 2, buf));
        buf[0] = (char)(buf[0] - 32);
        CHECK(rec_contains(s, no, fields, 2, buf));
        CHECK(!rec_contains(s, no, fields + 1, 1, "\001"));
        CHECK(rec_contains(s, no, fields, 1, ""));
    }
    rec_type_destroy(m);
}

/* Stamps with and without a time, one after the other: in order the view needs
 * no sort. */
static void test_stamps(void)
{
    static const char head[] = "%schema x\n%sort at\n%field at stamp At\n"
        "%field t text T";
    static const struct {
        const char *a, *b;
        u8 lined;
    } pair[] = {
        { "2026-12-28 09:00", "2026-12-29", 1 },
        { "2026-12-28", "2026-12-29 09:00", 1 },
        { "2026-12-29", "2026-12-29 09:00", 1 },
        { "2026-12-29 09:00", "2026-12-29", 0 },
        { "2026-12-29 09:00", "2026-12-28", 0 },
        { "2026-12-29", "2026-12-28 09:00", 0 },
        { "2026-12-29", "2026-12-29 00:00", 0 },    /* the ids decide */
        { "2026-12-28", "2026-12-29 9:00", 0 },
        { "2026-12-28", "2026-12-29 09:00x", 0 }
    };
    static char file[200];
    RecView *v;
    void *m;
    IoRd r;
    u16 i, n;

    for (i = 0; i < GUS_COUNT(pair); i++) {
        n = gus_fmt(file, sizeof file, "%%gus rec 1\n%s\n@1\t%s\tx\n"
                    "@2\t%s\ty\n", head, pair[i].a, pair[i].b);
        io_rd_mem(&r, (const u8 *)file, n);
        CHECK_EQ(rec_type_load(&m, &r, head), GE_OK);
        CHECK_EQ(rec_count((RecSet *)m), 2);
        CHECK_EQ(((RecSet *)m)->lined, pair[i].lined);
        CHECK_EQ(rec_view_new(&v, (RecSet *)m, NULL), GE_OK);
        rec_view_finish(v);
        if (pair[i].lined)
            CHECK(rec_cmp((RecSet *)m, &((RecSet *)m)->sort, 0, 1) < 0);
        rec_view_free(v);
        rec_type_destroy(m);
    }
}

int main(void)
{
    mem_init(200000UL, 60000UL, 0);
    GT_RUN(test_pieces);
    GT_RUN(test_same);
    GT_RUN(test_views);
    GT_RUN(test_late_error);
    GT_RUN(test_waste);
    GT_RUN(test_look_on);
    GT_RUN(test_stamps);
    CHECK_EQ(mem_used(), 0);
    mem_shutdown();
    return GT_END();
}
