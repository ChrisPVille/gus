/* t_recidx.c -- the index beside a record file: opening with it gives the same
 * as opening without, whatever was changed, and whatever became of the index
 * when the power went. */
#include "t_rec.h"
#include "doc_int.h"

#define N 700
#define FILE_A "a.grf"
#define FILE_B "b.grf"

static const RecSort by_size = { 2, { F_SIZE, F_NAME, 0 }, 0 };
static const RecSort by_born = { 1, { F_BORN, 0, 0 }, 1 };
static const RecSort by_kind = { 2, { F_KIND, F_SIZE, 0 }, 0 };
static u16 made;                /* keys worked out */

typedef struct Key {
    u16 first, last;
    u16 len;
} Key;

/* A range from the size on, and the length of the record. */
static void key_fn(void *ctx, RecNo no, void *key)
{
    const RecSet *s = *(RecSet **)ctx;
    Key *k = (Key *)key;
    i32 v;
    MemH h;

    made++;
    if (rec_get_num(s, no, F_SIZE, &v)) {
        k->first = (u16)v;
        k->last = (u16)(v + 5);
    }
    (void)rec_lock(s, no, &k->len, &h);
    mem_unlock(h);
}

typedef struct Book {
    Doc *d;
    RecSet *s;
    RecKeys *k;
} Book;

static void open_book(Book *b, const char *path, DocOpenInfo *info)
{
    rec_ix_hint(path);
    CHECK_EQ(doc_open(&b->d, &tr_type, path, 0, info), GE_OK);
    rec_ix_hint(NULL);
    b->s = rec_of(b->d);
    rec_ix_named(b->s, path);
    CHECK_EQ(rec_keys_new(&b->k, b->s, "toy1", sizeof(Key), key_fn, &b->s),
             GE_OK);
}

static void close_book(Book *b)
{
    rec_keys_free(b->k);
    doc_discard(b->d);
}

static void keys_all(Book *b)
{
    while (rec_keys_slice(b->k, 50))
        ;
    CHECK(rec_keys_ready(b->k));
}

static const char *side(const char *path)
{
    static char buf[GUS_PATH_MAX];

    CHECK_EQ(os_path_sidecar(buf, sizeof buf, path, 'j'), GE_OK);
    buf[strlen(buf) - 1] = (char)(os_names_83() ? 'I' : 'i');
    return buf;
}

static void copy(const char *from, const char *to)
{
    static u8 buf[2048];
    OsFile f = os_open(from, OS_RD), g = os_open(to, OS_WR | OS_CREATE |
                                                     OS_TRUNC);
    i16 n;

    CHECK(f >= 0 && g >= 0);
    while ((n = os_read(f, buf, sizeof buf)) > 0)
        CHECK_EQ(os_write(g, buf, (u16)n), n);
    os_close(f);
    os_close(g);
}

static void wipe(const char *path)
{
    char j[GUS_PATH_MAX];

    os_remove(side(path));
    CHECK_EQ(os_path_sidecar(j, sizeof j, path, 'j'), GE_OK);
    os_remove(j);
}

static void make_file(const char *path)
{
    static const char *const kind[] = { "low", "normal", "high", "" };
    OsFile f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);
    static u8 buf[1024];
    IoWr w;
    u16 i;

    io_wr_file(&w, f, buf, sizeof buf);
    io_puts(&w, "%gus rec 1\n" TR_SCHEMA "\n%next 5000\n%rev 3\n");
    for (i = 0; i < N; i++)
        io_printf(&w, "@%u\tn%04u\tg%u\t%u\t20%02u-%02u-%02u\t%s\t\t\t\tmore\n",
                  (unsigned)(1 + (i * 37U) % 4999U), (unsigned)i,
                  (unsigned)tr_rand(9), (unsigned)tr_rand(500),
                  (unsigned)tr_rand(40), (unsigned)(1 + tr_rand(12)),
                  (unsigned)(1 + tr_rand(28)), kind[tr_rand(4)]);
    CHECK_EQ(io_flush(&w), GE_OK);
    os_close(f);
}

/* Both sets have the same records in the same order. */
static void same_order(Book *a, Book *b, const RecSort *o)
{
    RecView *v, *w;
    u16 i, n, k;
    RecNo x, y;
    const u8 *p, *q;
    MemH h, g;
    int same = 1;

    CHECK_EQ(rec_view_new(&v, a->s, o), GE_OK);
    CHECK_EQ(rec_view_new(&w, b->s, o), GE_OK);
    rec_view_finish(v);
    rec_view_finish(w);
    CHECK_EQ(rec_view_count(v), rec_view_count(w));
    CHECK_EQ(rec_view_count(v), rec_count(a->s));
    for (i = 0; i < rec_view_count(v) && same; i++) {
        x = rec_view_at(v, i);
        y = rec_view_at(w, i);
        same = rec_id(a->s, x) == rec_id(b->s, y);
        p = rec_lock(a->s, x, &n, &h);
        q = rec_lock(b->s, y, &k, &g);
        same = same && n == k && memcmp(p, q, n) == 0;
        mem_unlock(h);
        mem_unlock(g);
    }
    CHECK(same);
    rec_view_free(v);
    rec_view_free(w);
}

static void write_to(Doc *d, const char *path)
{
    static u8 buf[1024];
    OsFile f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);
    IoWr w;

    CHECK(f >= 0);
    io_wr_file(&w, f, buf, sizeof buf);
    CHECK_EQ(doc_write(d, &w, 0), GE_OK);
    CHECK_EQ(io_flush(&w), GE_OK);
    os_close(f);
}

/* A book against one of the same file that has no index. */
static void compare(Book *a)
{
    static const RecSort plain = { 2, { F_NAME, F_GIVEN, 0 }, 0 };
    Book b;
    Key x, y;
    RecNo no, at, out[16];
    u16 n, i, found = 0, want = 0;
    int same = 1;

    write_to(a->d, FILE_B);
    wipe(FILE_B);
    open_book(&b, FILE_B, NULL);
    keys_all(a);
    keys_all(&b);
    CHECK_EQ(rec_count(a->s), rec_count(b.s));
    CHECK_EQ(a->s->next, b.s->next);
    same_order(a, &b, &plain);
    same_order(a, &b, &by_size);
    same_order(a, &b, &by_born);
    same_order(a, &b, &by_kind);
    for (no = REC_NONE; (no = rec_next(a->s, no)) != REC_NONE; ) {
        rec_keys_get(a->k, no, &x);
        rec_keys_get(b.k, rec_find(b.s, rec_id(a->s, no)), &y);
        same = same && memcmp(&x, &y, sizeof x) == 0;
        want = (u16)(want + (x.first <= 220 && x.last >= 200));
    }
    CHECK(same);
    for (at = 0; at != REC_NONE; ) {
        n = rec_keys_range(a->k, &at, 200, 220, out, 16);
        found = (u16)(found + n);
        for (i = 0; i < n; i++)
            CHECK(rec_id(a->s, out[i]) != 0);
    }
    CHECK_EQ(found, want);
    close_book(&b);
    wipe(FILE_B);
}

/* Sorts by two orders and has the index written. */
static void index_it(Book *b)
{
    RecView *v;

    CHECK_EQ(rec_view_new(&v, b->s, &by_size), GE_OK);
    rec_view_finish(v);
    CHECK_EQ(rec_view_sort(v, &by_born), GE_OK);
    rec_view_finish(v);
    CHECK_EQ(rec_view_sort(v, NULL), GE_OK);
    rec_view_finish(v);
    keys_all(b);
    rec_ix_finish(b->s, doc_path(b->d));
    rec_view_free(v);
}

/* The index is used: no scan, no sort, no key made. */
static void check_used(const char *path, const RecSort *o, int used)
{
    Book b;
    RecView *v;

    open_book(&b, path, NULL);
    CHECK_EQ(rec_ix_trying(b.s), b.s->scan != NULL);
    CHECK_EQ(rec_view_new(&v, b.s, o), GE_OK);
    CHECK_EQ(rec_view_count(v) == rec_count(b.s) && !rec_view_busy(v), used);
    made = 0;
    keys_all(&b);
    CHECK_EQ(made == 0, used);
    rec_view_free(v);
    close_book(&b);
}

static void test_open(void)
{
    Book b;

    make_file(FILE_A);
    wipe(FILE_A);
    check_used(FILE_A, &by_size, 0);
    open_book(&b, FILE_A, NULL);
    index_it(&b);
    close_book(&b);
    check_used(FILE_A, &by_size, 1);
    check_used(FILE_A, &by_born, 1);
    open_book(&b, FILE_A, NULL);
    compare(&b);
    close_book(&b);
    /* An order that is new gets in. */
    open_book(&b, FILE_A, NULL);
    {
        RecView *v;

        CHECK_EQ(rec_view_new(&v, b.s, &by_kind), GE_OK);
        rec_view_finish(v);
        rec_ix_finish(b.s, FILE_A);     /* the keys are not known */
        rec_view_free(v);
    }
    close_book(&b);
    check_used(FILE_A, &by_size, 1);
}

static void change(Book *b, int n)
{
    RecNo no;
    char buf[12];
    int i;

    for (i = 0; i < n; i++) {
        do
            no = tr_rand(b->s->top);
        while (rec_id(b->s, no) == 0);
        gus_fmt(buf, sizeof buf, "%u", (unsigned)tr_rand(500));
        switch (tr_rand(6)) {
        case 0:
            CHECK_EQ(rec_delete(b->d, rec_id(b->s, no), 0), GE_OK);
            break;
        case 1:
            (void)tr_add(b->d, buf, "new", tr_rand(500), 0);
            break;
        case 2:
            CHECK_EQ(rec_set(b->d, rec_id(b->s, no), F_NAME, buf, 0), GE_OK);
            break;
        case 3:
            if (doc_can_undo(b->d)) {
                CHECK_EQ(doc_undo(b->d), GE_OK);
                break;
            }
            /* fall through */
        default:
            CHECK_EQ(rec_set(b->d, rec_id(b->s, no), F_SIZE, buf, 0), GE_OK);
            break;
        }
    }
}

/* Orders of the index follow a few changes, also across saves. */
static void test_changes(void)
{
    static const u8 many[] = { 1, 5, 20, 33, 60, 3 };
    Book b;
    u16 i;

    make_file(FILE_A);
    wipe(FILE_A);
    open_book(&b, FILE_A, NULL);
    index_it(&b);
    close_book(&b);
    for (i = 0; i < sizeof many; i++) {
        open_book(&b, FILE_A, NULL);
        change(&b, many[i]);
        keys_all(&b);
        CHECK_EQ(doc_save(b.d), GE_OK);
        rec_ix_finish(b.s, FILE_A);
        /* and again, with numbers that are not places in the file */
        change(&b, 4);
        CHECK_EQ(doc_save(b.d), GE_OK);
        rec_ix_finish(b.s, FILE_A);
        close_book(&b);
        /* Those with few changes kept the orders though nobody used them. */
        if (many[i] <= 20)
            check_used(FILE_A, &by_size, 1);
        open_book(&b, FILE_A, NULL);
        change(&b, 2);
        compare(&b);
        close_book(&b);
        open_book(&b, FILE_A, NULL);
        index_it(&b);
        close_book(&b);
    }
}

/* The power goes after each write of the index; then with changes in the
 * journal. */
static void test_power(void)
{
    Book b;
    DocOpenInfo info;
    u16 k;
    int more = 1;

    make_file(FILE_A);
    wipe(FILE_A);
    open_book(&b, FILE_A, NULL);
    index_it(&b);
    close_book(&b);
    for (k = 1; more; k++) {
        open_book(&b, FILE_A, NULL);
        keys_all(&b);
        CHECK_EQ(rec_set(b.d, rec_id(b.s, (RecNo)k), F_SIZE, "77", 0), GE_OK);
        CHECK_EQ(doc_save(b.d), GE_OK);
        {
            u16 i;

            for (i = 0; i < k && more; i++)
                more = rec_ix_slice(b.s, FILE_A);
        }
        if (k % 3 == 0) {
            CHECK_EQ(rec_set(b.d, rec_id(b.s, 9), F_NAME, "zz", 0), GE_OK);
            CHECK_EQ(rec_delete(b.d, rec_id(b.s, 5), 0), GE_OK);
        }
        CHECK_EQ(doc_flush(b.d), GE_OK);
        rec_keys_free(b.k);
        lk_release(b.d->path, b.d->lock_time);
        doc_abandon(b.d);
        open_book(&b, FILE_A, &info);
        CHECK_EQ(info.recovered_ops, k % 3 == 0 ? 2 : 0);
        if (k % 4 == 0 || !more || k < 6) {
            compare(&b);
            close_book(&b);
        } else {
            close_book(&b);
        }
        open_book(&b, FILE_A, NULL);
        index_it(&b);
        close_book(&b);
    }
    CHECK(k > 15);
}

/* An index of another file, cut, or with a byte changed is not used or does
 * no harm. */
static void test_damage(void)
{
    static u8 buf[512];
    Book b;
    OsFile f;
    i32 size, at;

    make_file(FILE_A);
    wipe(FILE_A);
    open_book(&b, FILE_A, NULL);
    index_it(&b);
    close_book(&b);
    copy(side(FILE_A), "good.ix");
    f = os_open("good.ix", OS_RD);
    size = os_seek(f, 0, OS_SEEK_END);
    os_close(f);
    for (at = 0; at < size; at += at < 400 ? 23 : 1777) {
        copy("good.ix", side(FILE_A));
        f = os_open(side(FILE_A), OS_RDWR);
        CHECK(f >= 0);
        if (at / 23 % 2 == 0) {
            CHECK_EQ(os_truncate(f, (u32)at), GE_OK);
        } else {
            os_seek(f, at, OS_SEEK_SET);
            CHECK_EQ(os_read(f, buf, 1), 1);
            buf[0] ^= 0x41;
            os_seek(f, at, OS_SEEK_SET);
            CHECK_EQ(os_write(f, buf, 1), 1);
        }
        os_close(f);
        open_book(&b, FILE_A, NULL);
        compare(&b);
        close_book(&b);
    }
    /* That of another file. */
    make_file(FILE_A);
    copy("good.ix", side(FILE_A));
    open_book(&b, FILE_A, NULL);
    compare(&b);
    close_book(&b);
    os_remove("good.ix");
}

/* Finding a text gives what looking at each record gives. */
static void test_find(void)
{
    static const char *const text[] = { "n01", "7", "more", "g3", "low",
        "Al", "2012-0", "n0123", "zz", "e", "@", "\t", "s\\", "n5" };
    static const u8 field[] = { REC_ANY, F_NAME, REC_ANY, F_GIVEN, F_NOTE };
    static const RecSort *const sort[] = { NULL, &by_size };
    Book b;
    RecView *v;
    RecFilter f;
    RecTest *t;
    RecNeedle k;
    RecNo no;
    u16 i, j, want, step;
    int same;

    make_file(FILE_A);
    wipe(FILE_A);
    open_book(&b, FILE_A, NULL);
    for (step = 0; step < 4; step++) {
        CHECK_EQ(rec_view_new(&v, b.s, sort[step & 1]), GE_OK);
        rec_view_finish(v);
        for (i = 0; i < GUS_COUNT(text) * GUS_COUNT(field); i++) {
            memset(&f, 0, sizeof f);
            t = rec_filter_add(&f, REC_HAS, field[i % GUS_COUNT(field)],
                               text[i % GUS_COUNT(text)]);
            CHECK_EQ(rec_view_filter(v, &f), GE_OK);
            if (i % 5 == 0) {           /* a change in between */
                (void)rec_view_slice(v, 0);
                change(&b, 1);
            }
            rec_view_finish(v);
            rec_needle(t, &k);
            for (want = 0, no = REC_NONE; (no = rec_next(b.s, no)) !=
                 REC_NONE; )
                want = (u16)(want + (rec_match(b.s, t, &k, no) != 0));
            CHECK_EQ(rec_view_count(v), want);
            for (j = 1, same = 1; j < rec_view_count(v); j++)
                same = same && rec_cmp(b.s, rec_view_order(v),
                                       rec_view_at(v, (u16)(j - 1)),
                                       rec_view_at(v, j)) < 0;
            CHECK(same);
        }
        rec_view_free(v);
        change(&b, 70);
        CHECK_EQ(rec_set(b.d, rec_id(b.s, rec_next(b.s, REC_NONE)), F_NOTE,
                         "A\tb\\s\nmore", 0), GE_OK);
    }
    close_book(&b);
}

/* What the keys say is what the records say: one by one, as ranges and as
 * tests of a filter, also while they are not ready. */
static void test_keys(void)
{
    static RecNo out[40];
    DocOpenInfo info;
    RecFilter f;
    RecTest *t;
    RecView *v;
    RecNo at, no;
    Book b;
    u16 n, i, lo, hi, want, got;
    i32 x;
    int round, same;
    Key k;

    wipe(FILE_A);
    make_file(FILE_A);
    open_book(&b, FILE_A, &info);
    CHECK(rec_keys_of(b.s, "toy1") == b.k);
    CHECK(rec_keys_of(b.s, "toy2") == NULL);
    CHECK(rec_keys_ctx(b.k) == &b.s);
    for (round = 0; round < 4; round++) {
        if (round > 0) {
            change(&b, 60);
            keys_all(&b);
        }
        /* As if memory was wanted for something else, now and then. */
        for (i = tr_rand(3); i > 0; i--)
            (void)rec_keys_trim(b.s);
        if (round == 2) {
            while (rec_keys_trim(b.s))
                ;
            change(&b, 40);
            CHECK_EQ(rec_set_num(b.d, rec_id(b.s, 3), F_SIZE, 77, 0), GE_OK);
        }
        for (same = 1, no = REC_NONE; (no = rec_next(b.s, no)) != REC_NONE; ) {
            rec_keys_get(b.k, no, &k);
            if (rec_get_num(b.s, no, F_SIZE, &x))
                same = same && k.first == (u16)x && k.last == (u16)(x + 5);
            else
                same = same && k.first == 0xFFFFU;
        }
        CHECK(same);
        for (i = 0; i < 12; i++) {
            lo = tr_rand(500);
            hi = (u16)(lo + tr_rand(60));
            for (want = 0, no = REC_NONE; (no = rec_next(b.s, no)) !=
                 REC_NONE; )
                want = (u16)(want + (rec_get_num(b.s, no, F_SIZE, &x) &&
                                     x <= (i32)hi && x + 5 >= (i32)lo));
            if (rec_keys_ready(b.k)) {
                for (got = 0, at = 0, same = 1; at != REC_NONE; ) {
                    n = rec_keys_range(b.k, &at, lo, hi, out,
                                       (u16)(1 + tr_rand(40)));
                    got = (u16)(got + n);
                    while (n-- > 0)
                        same = same && rec_get_num(b.s, out[n], F_SIZE, &x) &&
                            x <= (i32)hi && x + 5 >= (i32)lo;
                }
                CHECK(same);
                CHECK_EQ(got, want);
            }
            memset(&f, 0, sizeof f);
            t = rec_filter_add(&f, REC_KEY16, 0, "toy1");
            t->lo = 0;
            t->hi = hi;
            t = rec_filter_add(&f, REC_KEY16, 2, "toy1");
            t->lo = lo;
            t->hi = 0xFFFE;
            CHECK_EQ(rec_view_new(&v, b.s, &by_size), GE_OK);
            CHECK_EQ(rec_view_filter(v, &f), GE_OK);
            rec_view_finish(v);
            CHECK_EQ(rec_view_count(v), want);
            t->op |= REC_NOT;
            CHECK_EQ(rec_view_filter(v, &f), GE_OK);
            rec_view_finish(v);
            for (same = 1, n = 0; n < rec_view_count(v); n++)
                same = same && rec_get_num(b.s, rec_view_at(v, n), F_SIZE,
                                           &x) && x + 5 < (i32)lo;
            CHECK(same);
            rec_view_free(v);
        }
    }
    close_book(&b);
}

/* Opening it makes no key. */
static void check_keys(const char *path, int used)
{
    Book b;

    open_book(&b, path, NULL);
    made = 0;
    keys_all(&b);
    CHECK_EQ(made == 0, used);
    CHECK_EQ(rec_count(b.s), 600);
    close_book(&b);
}

/* A new file that is written and closed at once, as an import does, has its
 * index; another change of it only renews one that there is. */
static void test_at_once(void)
{
    static const char path[] = "once.grf";
    RecBulk *bulk;
    RecDraft *r;
    char name[60];
    Book b;
    u32 id;
    u16 i;

    CHECK_EQ(rec_doc_open(&b.d, &tr_type, path, DOC_CREATE, NULL), GE_OK);
    b.s = rec_of(b.d);
    CHECK_EQ(rec_keys_new(&b.k, b.s, "toy1", sizeof(Key), key_fn, &b.s),
             GE_OK);
    CHECK_EQ(rec_bulk_new(&bulk, b.d), GE_OK);
    CHECK_EQ(rec_draft_new(&r, b.s, REC_NONE), GE_OK);
    for (i = 0; i < 600; i++) {
        rec_draft_clear(r);
        gus_fmt(name, sizeof name, "a name that is not short %u", i);
        CHECK_EQ(rec_draft_set(r, F_NAME, name), GE_OK);
        CHECK_EQ(rec_bulk_add(bulk, r, 0, &id), GE_OK);
    }
    CHECK_EQ(rec_bulk_flush(bulk), GE_OK);
    rec_bulk_free(bulk);
    rec_draft_free(r);
    CHECK_EQ(rec_doc_save(b.d, 1), GE_OK);
    close_book(&b);
    check_keys(path, 1);
    open_book(&b, path, NULL);
    CHECK_EQ(rec_set(b.d, 5, F_NAME, "another", 0), GE_OK);
    CHECK_EQ(rec_doc_save(b.d, 0), GE_OK);
    close_book(&b);
    check_keys(path, 1);
    wipe(path);                         /* there is none: it is not made */
    open_book(&b, path, NULL);
    CHECK_EQ(rec_set(b.d, 6, F_NAME, "another", 0), GE_OK);
    CHECK_EQ(rec_doc_save(b.d, 0), GE_OK);
    close_book(&b);
    check_keys(path, 0);
}

int main(void)
{
    CHECK_EQ(mem_init(300000UL, 100000UL, 0), GE_OK);
    GT_RUN(test_open);
    GT_RUN(test_changes);
    GT_RUN(test_power);
    GT_RUN(test_damage);
    GT_RUN(test_find);
    GT_RUN(test_keys);
    GT_RUN(test_at_once);
    wipe(FILE_A);
    wipe(FILE_B);
    os_remove(FILE_A);
    os_remove(FILE_B);
    CHECK_EQ(mem_used(), 0);
    mem_shutdown();
    return GT_END();
}
