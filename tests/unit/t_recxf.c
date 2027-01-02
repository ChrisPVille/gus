/* t_recxf.c -- ids from grants, and the transform of operations on record sets
 * (src/rec/recxf.c): each cell of the table in docs/phase3/transform.md, 1.7.2,
 * then random operations and lists of them on random sets.
 *
 * Operations are written as text here, as in
 *     A 7 x|y         a record with the columns x and y
 *     B 7 x|y;z;      two, 7 and 8. C and D as well; D has the id alone
 *     s 7 1 new       p title new       f 2 c text C
 * and lists of them with '/' between; '+' in front: DOC_JOIN. */
#include "t_rec.h"
#include "docxf.h"

#ifdef GUS_HOST
#define PAIRS 100000L
#define LISTS 20000L
#else
#define PAIRS 300L
#define LISTS 60L
#endif
#define SUM_IS 2520534624UL    /* of XF_FILE */
#define OP 400                  /* bytes of one in these tests */

#define XF_SCHEMA "%schema toy\n%field a text A\n%field b text B\n" \
    "%field c text C\n%title Old\n"
#define XF_FILE "%gus rec 1\n" XF_SCHEMA \
    "@1\ta1\tb1\tc1\n@2\ta2\tb2\tc2\n@3\ta3\tb3\tc3\n@4\ta4\tb4\tc4\n" \
    "@5\ta5\tb5\tc5\n"

static char was[2][1200];       /* for a failure: what the lists were */

/* ---- operations as text ---- */

static u32 number(const char **p)
{
    u32 v = 0;

    while (gus_isdigit((u8)**p))
        v = v * 10 + (u32)(*(*p)++ - '0');
    if (**p == ' ')
        ++*p;
    return v;
}

static void put_bytes(IoWr *w, const char *p, const char *end, int counted)
{
    if (counted)
        io_put_varint(w, (u32)(end - p));
    for (; p < end; p++)
        io_putc(w, *p == '|' ? '\t' : *p == ';' ? '\n' : *p);
}

/* The operation at *p, which is moved to the next one. */
static u16 from_text(const char **p, u8 *op, u8 *flags)
{
    const char *s = *p, *end, *q;
    IoWr w;

    *flags = 0;
    if (*s == '+') {
        *flags = DOC_JOIN;
        s++;
    }
    for (end = s; *end && *end != '/'; end++)
        ;
    *p = *end ? end + 1 : end;
    io_wr_mem(&w, op, OP);
    io_putc(&w, *s);
    q = s + 2;
    switch (*s) {
    case 's':
        io_put_varint(&w, number(&q));
        io_put_varint(&w, number(&q));
        break;
    case 'p':
        for (s = q; *q != ' '; q++)
            ;
        put_bytes(&w, s, q++, 1);
        break;
    default:
        io_put_varint(&w, number(&q));
        break;
    }
    put_bytes(&w, GUS_MIN(q, end), end, *s == 's' || *s == 'f' ||
              (*s >= 'a' && op[0] == 'p'));
    CHECK_EQ(w.err, GE_OK);
    return w.len;
}

static void text_bytes(IoWr *w, const RecOpText *t)
{
    u16 i;

    for (i = 0; i < t->n; i++)
        io_putc(w, t->p[i] == '\t' ? '|' : t->p[i] == '\n' ? ';' : t->p[i]);
}

static void to_text(IoWr *w, const u8 *op, u16 n, u8 flags)
{
    RecOp o;

    CHECK_EQ(rec_op_read(&o, op, n), GE_OK);
    if (w->len > 0)
        io_putc(w, '/');
    if (flags & DOC_JOIN)
        io_putc(w, '+');
    io_putc(w, o.kind);
    io_putc(w, ' ');
    if (o.kind == 'p')
        text_bytes(w, &o.key);
    else
        io_put_u32(w, o.kind == 'f' ? o.field : o.id);
    if (o.kind == 's') {
        io_putc(w, ' ');
        io_put_u32(w, o.field);
    }
    if (o.kind != 'D') {
        io_putc(w, ' ');
        text_bytes(w, &o.new_);
    }
}

/* ---- models ---- */

static int xf_load(void **m, const char *text)
{
    IoRd r;

    io_rd_mem(&r, (const u8 *)text, (u16)strlen(text));
    return rec_type_load(m, &r, XF_SCHEMA);
}

static u8 full[2 * OP];         /* the operation that apply() made and did */
static u16 full_n;              /* 0: it changed nothing */

/* Does a bare operation as doc_apply() would. */
static int apply(void *m, const u8 *op, u16 n)
{
    static u8 bare[OP];
    u16 k;
    int rc = rec_type_complete(m, op, n, full, sizeof full, &full_n);

    if (rc != GE_OK || full_n == 0)
        return rc;
    CHECK_EQ(rec_type_bare(full, full_n, bare, sizeof bare, &k), GE_OK);
    CHECK(op[0] == 'C' || (k == n && memcmp(bare, op, n) == 0));
    return rec_type_apply(m, full, full_n);
}

static int apply_text(void *m, const char *text)
{
    u8 op[OP], flags;
    u16 n;
    int rc = GE_OK;

    while (*text && rc == GE_OK) {
        n = from_text(&text, op, &flags);
        rc = apply(m, op, n);
    }
    return rc;
}

static u16 line(const char *p)
{
    u16 n = 0;

    while (p[n] && p[n] != '\n')
        n++;
    return n;
}

/* Header lines of a that b has, too; those of fields in the same order. */
static u16 lines_in(const RecSet *a, const RecSet *b)
{
    const char *p = a->head.p, *q, *from = b->head.p;
    u16 n, same = 0;
    int field;

    for (; *p; p += n + 1) {
        n = line(p);
        field = strncmp(p, "%field ", 7) == 0;
        for (q = field ? from : b->head.p; *q; q += line(q) + 1)
            if (line(q) == n && memcmp(p, q, n) == 0) {
                same++;
                if (field)
                    from = q + n + 1;
                break;
            }
    }
    return same;
}

static u16 lines_of(const RecSet *s)
{
    const char *p = s->head.p;
    u16 n = 0;

    for (; *p; p += line(p) + 1)
        n++;
    return n;
}

/* Without the empty columns at the end, as in the file (grf.md): a record that
 * was read with some loses them when one of its last columns is set, and does not get
 * them back when that is undone. */
static u16 trimmed(const u8 *p, u16 n)
{
    while (n > 0 && p[n - 1] == '\t')
        n--;
    return n;
}

/* Whether two sets are the same but for the order of records and of header
 * lines. This looks at all there is, and not at any checksum. */
static int same_model(const RecSet *a, const RecSet *b)
{
    RecNo i = REC_NONE, k;
    const u8 *p, *q;
    u16 n, m;
    MemH h, g;
    int same = 1;

    if (rec_count(a) != rec_count(b) || a->nfields != b->nfields ||
        a->head.len != b->head.len || lines_of(a) != lines_of(b) ||
        lines_in(a, b) != lines_of(a) || lines_in(b, a) != lines_of(a))
        return 0;
    while (same && (i = rec_next(a, i)) != REC_NONE) {
        k = rec_find(b, rec_id(a, i));
        if (k == REC_NONE)
            return 0;
        p = rec_lock(a, i, &n, &h);
        q = rec_lock(b, k, &m, &g);
        n = trimmed(p, n);
        same = n == trimmed(q, m) && memcmp(p, q, n) == 0;
        mem_unlock(g);
        mem_unlock(h);
    }
    return same;
}

/* The same, and what the checksums say. */
static int equal(void *a, void *b)
{
    CHECK_EQ(tr_type.checksum(a), tr_type.checksum(b));
    return same_model((RecSet *)a, (RecSet *)b);
}

/* ---- the transform of one pair ---- */

static u8 got_op[2][4][OP];
static u16 got_len[2][4];
static u8 got_flags[2][4];
static int got_n[2];

static int on_emit(void *ctx, int side, const u8 *op, u16 n, u8 flags)
{
    int i = got_n[side]++;

    CHECK(ctx == (void *)got_n && i < 4 && n <= OP);
    memcpy(got_op[side][i], op, n);
    got_len[side][i] = n;
    got_flags[side][i] = flags;
    return GE_OK;
}

/* What note was told, as text: what, side, key and value. */
static char noted[2 * OP];

static void on_note(void *ctx, int what, int loser, const u8 *key, u16 klen,
                    const u8 *value, u16 vlen)
{
    u16 at = (u16)strlen(noted);
    u32 id, field;
    int k;

    CHECK(ctx == (void *)got_n && vlen < OP);
    if (at > 0)
        noted[at++] = '/';
    noted[at] = 0;
    if (what == REC_LOST_PROP) {
        gus_fmt(noted + at, sizeof noted - at, "prop %c ", 'a' + loser);
        at = (u16)strlen(noted);
        memcpy(noted + at, key, klen);
        at = (u16)(at + klen);
    } else {
        k = gus_vget(key, key + klen, &id);
        CHECK(k > 0 && k + gus_vget(key + k, key + klen, &field) == (int)klen);
        gus_fmt(noted + at, sizeof noted - at, "%s %c %lu %lu",
                what == REC_LOST_FIELD ? "field" : "record", 'a' + loser,
                (unsigned long)id, (unsigned long)field);
        at = (u16)strlen(noted);
    }
    noted[at++] = ' ';
    memcpy(noted + at, value, vlen);
    noted[at + vlen] = 0;
}

static int pair(const u8 *a, u16 an, u8 af, const u8 *b, u16 bn, u8 bf)
{
    static u8 work[4 * OP + 512];
    DocXf x;

    memset(&x, 0, sizeof x);
    x.emit = on_emit;
    x.note = on_note;
    noted[0] = 0;
    x.ctx = got_n;
    x.work = work;
    x.room = (u16)(2 * (an + bn) + 512);
    got_n[0] = got_n[1] = 0;
    return tr_type.transform(a, an, af, b, bn, bf, &x);
}

static const char *got_text(int side)
{
    static char buf[2][OP];
    IoWr w;
    int i;

    io_wr_mem(&w, (u8 *)buf[side], OP - 1);
    for (i = 0; i < got_n[side]; i++)
        to_text(&w, got_op[side][i], got_len[side][i], got_flags[side][i]);
    buf[side][w.len] = 0;
    return buf[side];
}

static int apply_got(void *m, int side)
{
    int i, rc = GE_OK;

    for (i = 0; i < got_n[side] && rc == GE_OK; i++)
        rc = apply(m, got_op[side][i], got_len[side][i]);
    return rc;
}

/* a, the earlier, against b: what they become, NULL: refused. */
static void cell(const char *a, const char *b, const char *a2, const char *b2)
{
    u8 op[2][OP], f[2];
    const char *p = a, *q = b;
    u16 an = from_text(&p, op[0], &f[0]), bn = from_text(&q, op[1], &f[1]);
    void *x, *y;
    int rc = pair(op[0], an, f[0], op[1], bn, f[1]);

    CHECK_EQ(rc, a2 == NULL ? DOC_XF_REFUSE : GE_OK);
    if (rc == GE_OK && a2 != NULL) {
        CHECK_STR(got_text(0), a2);
        CHECK_STR(got_text(1), b2);
        CHECK_EQ(xf_load(&x, XF_FILE), GE_OK);
        CHECK_EQ(xf_load(&y, XF_FILE), GE_OK);
        CHECK_EQ(apply_text(x, a), GE_OK);
        CHECK_EQ(apply_text(y, b), GE_OK);
        CHECK_EQ(apply_got(x, 1), GE_OK);
        CHECK_EQ(apply_got(y, 0), GE_OK);
        CHECK(equal(x, y));
        rec_type_destroy(x);
        rec_type_destroy(y);
    }
    if (gt_fails)
        printf("  %s against %s\n", a, b);
}

/* Both stay as they are, whichever is the earlier. */
static void both_stay(const char *a, const char *b)
{
    cell(a, b, a, b);
    cell(b, a, b, a);
}

static void refused(const char *a, const char *b)
{
    cell(a, b, NULL, NULL);
    cell(b, a, NULL, NULL);
}

static void test_table(void)
{
    /* New records with an id in common. */
    refused("A 7 x", "A 7 y");
    refused("A 8 x", "B 7 y;z;");
    refused("B 6 v;w;", "B 7 y;z;");
    both_stay("A 9 x", "B 7 y;z;");
    both_stay("A 6 x", "B 7 y;z;");
    both_stay("B 9 v;w;", "B 7 y;z;");
    both_stay("A 6 x", "A 7 x");
    /* Deletions. */
    cell("D 2", "D 2", "", "");
    both_stay("D 2", "D 3");
    cell("D 2", "s 2 1 new", "D 2", "");
    cell("s 2 1 new", "D 2", "", "D 2");
    cell("C 1 x;y;z;", "s 3 1 new", "C 1 x;y;z;", "");
    cell("s 1 1 new", "C 1 x;y;z;", "", "C 1 x;y;z;");
    both_stay("D 2", "s 3 1 new");
    both_stay("C 2 x;y;", "s 1 1 new");
    both_stay("C 2 x;y;", "s 4 1 new");
    /* One record of a bulk that goes: the bulk leaves it out. */
    cell("C 1 v;w;x;y;z;", "D 1", "C 2 w;x;y;z;", "");
    cell("C 1 v;w;x;y;z;", "D 3", "C 1 v;w;/+C 4 y;z;", "");
    cell("+C 1 v;w;x;y;z;", "D 5", "+C 1 v;w;x;y;", "");
    cell("C 3 x;", "D 3", "", "");
    /* In the other order, too: nobody's import comes back half. */
    cell("D 1", "C 1 v;w;x;y;z;", "", "C 2 w;x;y;z;");
    cell("D 3", "C 1 v;w;x;y;z;", "", "C 1 v;w;/+C 4 y;z;");
    cell("D 5", "+C 1 v;w;x;y;z;", "", "+C 1 v;w;x;y;");
    cell("D 3", "C 3 x;", "", "");
    both_stay("D 1", "C 2 w;x;");
    both_stay("D 4", "C 2 w;x;");
    /* Two bulks that go and have records in common. */
    cell("C 1 v;w;x;", "C 1 v;w;x;", "", "");
    cell("C 1 v;w;x;", "C 2 w;x;y;", "C 1 v;", "C 4 y;");
    cell("C 1 v;w;x;y;z;", "C 2 w;x;", "C 1 v;/+C 4 y;z;", "");
    cell("C 2 w;x;", "C 1 v;w;x;y;z;", "", "C 1 v;/+C 4 y;z;");
    both_stay("C 1 v;w;", "C 3 x;y;");
    /* Fields that are set. */
    cell("s 2 1 mine", "+s 2 1 yours", "", "+s 2 1 yours");
    cell("s 2 1 same", "s 2 1 same", "", "s 2 1 same");
    cell("s 2 1 mine", "s 2 1 ", "", "s 2 1 ");
    both_stay("s 2 1 mine", "s 2 2 yours");
    both_stay("s 2 1 mine", "s 3 1 yours");
    both_stay("s 2 2 ", "s 2 1 ");      /* the end of a record goes */
    both_stay("s 2 2 ", "s 2 5 far");
    /* Definitions of fields. */
    refused("f 0 a text:9 A", "f 1 b text:9 B");
    refused("f 3 d text D", "f 3 e text E");
    refused("f 2 ", "s 2 2 new");
    both_stay("f 2 ", "s 2 1 new");
    both_stay("f 2 c memo C", "s 2 2 new");
    both_stay("f 3 d text D", "A 7 1|2|3|4");
    both_stay("f 2 ", "A 7 1|2|3|4");
    /* Header lines. */
    cell("p title mine", "p title yours", "", "p title yours");
    cell("p title mine", "p title ", "", "p title ");
    cell("p title ", "p title yours", "", "p title yours");
    cell("p note mine", "p note yours", "", "p note yours");
    both_stay("p title mine", "p titles yours");
    /* The other pairs. */
    both_stay("A 7 x", "D 2");
    both_stay("A 7 x", "C 2 w;x;");
    both_stay("B 7 x;y;", "D 2");
    both_stay("B 7 x;y;", "C 1 v;w;");
    both_stay("A 7 x", "s 2 1 new");
    both_stay("B 7 x;y;", "s 2 1 new");
    both_stay("A 7 x", "p title new");
    both_stay("B 7 x;y;", "p title new");
    both_stay("B 7 x;y;", "f 3 d text D");
    both_stay("D 2", "p title new");
    both_stay("C 2 w;x;", "p title new");
    both_stay("D 2", "f 3 d text D");
    both_stay("C 2 w;x;", "f 2 ");
    both_stay("s 2 1 new", "p title new");
    both_stay("f 3 d text D", "p title new");
}

static void lost(const char *a, const char *b, const char *what)
{
    u8 op[2][OP], f[2];
    const char *p = a, *q = b;
    u16 an = from_text(&p, op[0], &f[0]), bn = from_text(&q, op[1], &f[1]);

    CHECK_EQ(pair(op[0], an, f[0], op[1], bn, f[1]), GE_OK);
    CHECK_STR(noted, what);
}

/* Who lost what, as in section 4 of the design. */
static void test_notes(void)
{
    lost("s 2 1 mine", "s 2 1 yours", "field a 2 1 mine");
    lost("s 2 1 mine", "s 2 1 ", "field a 2 1 mine");
    lost("s 2 1 ", "s 2 1 yours", "field a 2 1 ");
    lost("s 2 1 same", "s 2 1 same", "");
    lost("s 2 1 mine", "s 2 2 yours", "");
    lost("s 300 200 mine", "D 300", "record a 300 200 mine");
    lost("D 2", "s 2 1 yours", "record b 2 1 yours");
    lost("C 1 x;y;", "s 2 1 yours", "record b 2 1 yours");
    lost("s 2 1 mine", "C 1 x;y;", "record a 2 1 mine");
    lost("s 3 1 mine", "C 1 x;y;", "");
    lost("p title mine", "p title yours", "prop a title mine");
    lost("p title same", "p title same", "");
    lost("p title mine", "p note yours", "");
    lost("D 2", "D 2", "");
    lost("C 1 x;y;", "D 2", "");
    lost("A 7 x", "D 2", "");
}

static u32 sum_text(const char *file, const char *ops)
{
    void *m;
    u32 sum;

    CHECK_EQ(xf_load(&m, file), GE_OK);
    CHECK_EQ(apply_text(m, ops), GE_OK);
    sum = tr_type.checksum(m);
    CHECK(sum != 0);
    CHECK_EQ(mem_locks(), 0);
    rec_type_destroy(m);
    return sum;
}

/* What the checksum sees, and what replicas may differ in. */
static void test_checksum(void)
{
    static const char *const other[] = { "D 5", "A 6 x", "s 2 1 x", "s 2 1 ",
        "p title New", "p title ", "p note x", "f 0 a text Aa", "f 2 ",
        "f 3 d text D", "D 1/D 2/A 1 a2|b2|c2/A 2 a1|b1|c1",
        "f 0 b text B/f 1 a text A" };
    const u32 sum = sum_text(XF_FILE, "");
    void *x, *y;
    u16 i;

    for (i = 0; i < GUS_COUNT(other); i++) {
        if (sum_text(XF_FILE, other[i]) == sum) {
            CHECK(0);
            printf("  not seen: %s\n", other[i]);
        }
    }
    CHECK(sum_text(XF_FILE "a line\n", "") != sum);
    /* The same number on every target. */
    CHECK(sum == SUM_IS);
    /* The order of records and of header lines, next, rev, empty columns. */
    CHECK_EQ(sum_text(XF_FILE, "D 1/A 1 a1|b1|c1"), sum);
    CHECK_EQ(sum_text(XF_FILE, "A 9 x/D 9"), sum);
    CHECK_EQ(sum_text(XF_FILE, "p note x/p title "),
             sum_text(XF_FILE, "p title /p note x"));
    CHECK_EQ(sum_text(XF_FILE, "p title /p note x/p title Old"),
             sum_text(XF_FILE, "p note x"));
    CHECK_EQ(sum_text("%gus rec 1\n" XF_SCHEMA "%rev 7\n@1\ta\t\t\n", ""),
             sum_text("%gus rec 1\n" XF_SCHEMA "@1\ta\n", ""));
    /* Records without an order of fields are in that of their ids, in
     * whatever order they came (open question 9 of the design). */
    CHECK_EQ(xf_load(&x, XF_FILE), GE_OK);
    CHECK_EQ(xf_load(&y, XF_FILE), GE_OK);
    CHECK_EQ(apply_text(x, "A 8 x/D 2/A 6 y/A 7 z"), GE_OK);
    CHECK_EQ(apply_text(y, "A 6 y/A 7 z/A 8 x/D 2"), GE_OK);
    CHECK(equal(x, y));
    gus_strlcpy(was[0], tr_text(x, 0), sizeof was[0]);
    CHECK_STR(was[0], tr_text(y, 0));
    rec_type_destroy(x);
    rec_type_destroy(y);
}

/* Full operations, and such as are damaged. */
static void test_bad(void)
{
    static const char *const bad[] = { "D\2xy", "S\2\1\1a\1b", "P\1a\1b\1c",
        "F\1\1a\1b", "C\2x", "s\2\1\5a", "q\2\1", "D",
        "D\377\377\377\377\17" };
    static const char good[] = "D\1";
    static const char zero[] = "p\3a\0b\1x";
    u8 out[40];
    u16 i, n;

    for (i = 0; i < GUS_COUNT(bad); i++) {
        n = (u16)strlen(bad[i]);
        CHECK_EQ(pair((const u8 *)bad[i], n, 0, (const u8 *)good, 2, 0),
                 GE_FORMAT);
        CHECK_EQ(pair((const u8 *)good, 2, 0, (const u8 *)bad[i], n, 0),
                 GE_FORMAT);
    }
    CHECK_EQ(pair((const u8 *)zero, 7, 0, (const u8 *)good, 2, 0), GE_FORMAT);
    CHECK(tr_type.bare == rec_type_bare && tr_type.whole_steps);
    /* The bare form of each. */
    CHECK_EQ(rec_type_bare((const u8 *)"D\2xy", 4, out, sizeof out, &n),
             GE_OK);
    CHECK(n == 2 && memcmp(out, "D\2", 2) == 0);
    CHECK_EQ(rec_type_bare((const u8 *)"S\2\1\1a\1b", 7, out, sizeof out, &n),
             GE_OK);
    CHECK(n == 5 && memcmp(out, "s\2\1\1b", 5) == 0);
    CHECK_EQ(rec_type_bare((const u8 *)"P\1a\1b\1c", 7, out, sizeof out, &n),
             GE_OK);
    CHECK(n == 5 && memcmp(out, "p\1a\1c", 5) == 0);
    CHECK_EQ(rec_type_bare((const u8 *)"F\1\1a\1b", 6, out, sizeof out, &n),
             GE_OK);
    CHECK(n == 4 && memcmp(out, "f\1\1b", 4) == 0);
    CHECK_EQ(rec_type_bare((const u8 *)"s\1\1\1b", 5, out, sizeof out, &n),
             GE_OK);
    CHECK(n == 5 && memcmp(out, "s\1\1\1b", 5) == 0);
    CHECK_EQ(rec_type_bare((const u8 *)"B\1a\nb\n", 6, out, 5, &n),
             GE_TOOBIG);
    CHECK_EQ(rec_type_bare((const u8 *)"q\1", 2, out, sizeof out, &n),
             GE_FORMAT);
}

/* A bulk that goes takes with it what somebody else has changed since. To take
 * that back, as after a refusal (3.6), brings back the change, too. */
static void test_bulk_full(void)
{
    static u8 back[sizeof full];
    void *m;
    RecSet *s;
    u16 n;

    CHECK_EQ(xf_load(&m, XF_FILE), GE_OK);
    s = (RecSet *)m;
    CHECK_EQ(apply_text(m, "B 7 x|y;z;/s 7 1 new/C 7 x|y;z;"), GE_OK);
    CHECK_EQ(rec_count(s), 5);
    CHECK_EQ(rec_type_invert(full, full_n, back, sizeof back, &n), GE_OK);
    CHECK_EQ(rec_type_apply(m, back, n), GE_OK);
    CHECK_STR(tr_field(s, 7, 0), "x");
    CHECK_STR(tr_field(s, 7, 1), "new");
    CHECK_STR(tr_field(s, 8, 0), "z");
    /* One that is not there any more; no room. */
    CHECK_EQ(apply_text(m, "D 8/C 7 x|y;z;"), GE_NOTFOUND);
    CHECK_EQ(rec_type_complete(m, (const u8 *)"C\1x\n", 4, full, 9, &n),
             GE_TOOBIG);
    CHECK_EQ(mem_locks(), 0);
    rec_type_destroy(m);
}

/* What no transform can see: two changes that fit one by one and not together.
 * Both replicas find that out, with the same error. */
static void test_too_big(void)
{
    u8 *op = (u8 *)mem_palloc(REC_TEXT_MAX + 16);
    u8 *big = (u8 *)mem_palloc(REC_TEXT_MAX);
    u16 cap = REC_TEXT_MAX + 16, n;
    void *m[2];
    RecOp o;
    u8 *out = (u8 *)mem_palloc(2 * REC_TEXT_MAX + 32);
    int i, k, last = GE_OK;

    memset(&o, 0, sizeof o);
    memset(big, 'x', REC_TEXT_MAX);
    o.kind = 's';
    o.id = 2;
    o.new_.n = REC_TEXT_MAX;
    o.new_.p = big;
    for (i = 0; i < 2; i++) {
        CHECK_EQ(xf_load(&m[i], XF_FILE), GE_OK);
        for (k = 0; k < 3; k++) {       /* in another order each time */
            o.field = (u32)(i ? 2 - k : k);
            CHECK_EQ(rec_op_write(&o, op, cap, &n), GE_OK);
            CHECK_EQ(rec_type_complete(m[i], op, n, out, 2 * REC_TEXT_MAX + 32,
                                       &n), GE_OK);
            last = rec_type_apply(m[i], out, n);
            CHECK_EQ(last, k < 2 ? GE_OK : GE_TOOBIG);
        }
        rec_type_destroy(m[i]);
    }
    mem_pfree(big);
    mem_pfree(out);
    mem_pfree(op);
}

/* ---- random operations ---- */

typedef struct What {           /* what random_op() made */
    u8 kind;
    u32 id, n;                  /* of records; field in n for a definition */
    u16 field;
    u8 empty;
} What;

static u32 fresh;               /* the next id that was never used */
static const What *other;       /* the operation that this one is to meet, or NULL:
                                 * left to chance they seldom do */

static u16 value(char *p, u16 most)
{
    static const char *const odd[] = { "\\n", "\\t", "\\\\", "\x0B", "\xE9" };
    u16 n = tr_rand(most), i = 0;

    while (i < n) {
        if (tr_rand(8) == 0) {
            strcpy(p + i, odd[tr_rand(5)]);
            i = (u16)(i + strlen(p + i));
        } else
            p[i++] = (char)('a' + tr_rand(26));
    }
    return i;
}

static void random_record(IoWr *w)
{
    char buf[16];
    u16 cols = tr_rand(8);

    for (;;) {
        io_write(w, buf, tr_rand(3) ? value(buf, 10) : 0);
        if (cols-- == 0)
            break;
        io_putc(w, '\t');
    }
}

/* One that is there. */
static u32 some_id(const RecSet *s)
{
    u16 k = tr_rand(rec_count(s));
    RecNo no = rec_next(s, REC_NONE);
    u32 id;

    if (other != NULL && other->id > 0 && tr_rand(2)) {
        id = other->id + tr_rand((u16)(other->n + 1));
        if (rec_find(s, id) != REC_NONE)
            return id;
    }
    while (k-- > 0)
        no = rec_next(s, no);
    return rec_id(s, no);
}

/* A new one, or one that was there once: then it can be made by both sides, as
 * when both take back that they deleted it. */
static u32 free_id(const RecSet *s, u16 n)
{
    u32 id = fresh - tr_rand((u16)GUS_MIN(fresh, 12));

    if (other != NULL && other->id > 0 && tr_rand(2))
        id = other->id + tr_rand((u16)(other->n + 1));
    if (tr_rand(6) == 0 && id > 0 && !rec_any(s, id, n)) {
        fresh = GUS_MAX(fresh, id + n);
        return id;
    }
    id = fresh;
    fresh += n;
    return id;
}

/* A bare operation that can be applied to s. */
static u16 random_op(const RecSet *s, u8 *op, What *t)
{
    static const char kinds[] = "AABCDDsssssssppf";
    static const char *const keys[] = { "title", "note", "view", "tit" };
    char buf[40];
    u16 n = 0, i, len;
    const u8 *p;
    RecNo no;
    MemH h;
    IoWr w;

    memset(t, 0, sizeof *t);
    do
        t->kind = (u8)kinds[tr_rand(sizeof kinds - 1)];
    while ((rec_count(s) < 3 && t->kind != 'A' && t->kind != 'B') ||
           (rec_count(s) > 16 && (t->kind == 'A' || t->kind == 'B')));
    if (other != NULL && strchr("spf", other->kind) != NULL && tr_rand(4) == 0)
        t->kind = other->kind;
    io_wr_mem(&w, op, OP);
    io_putc(&w, t->kind);
    t->n = 1;
    switch (t->kind) {
    case 'A':
        t->id = free_id(s, 1);
        io_put_varint(&w, t->id);
        random_record(&w);
        break;
    case 'B':
        t->n = 1U + tr_rand(5);
        t->id = free_id(s, (u16)t->n);
        io_put_varint(&w, t->id);
        for (i = 0; i < t->n; i++) {
            random_record(&w);
            io_putc(&w, '\n');
        }
        break;
    case 'C':
        t->id = some_id(s);
        while (tr_rand(4) && rec_find(s, t->id - 1) != REC_NONE)
            t->id--;
        io_put_varint(&w, t->id);
        for (t->n = 0; (no = rec_find(s, t->id + t->n)) != REC_NONE &&
                       (t->n == 0 || tr_rand(5)) && w.len < OP / 2; t->n++) {
            p = rec_lock(s, no, &len, &h);
            io_write(&w, p, GUS_MIN(len, 30));
            mem_unlock(h);
            io_putc(&w, '\n');
        }
        break;
    case 'D':
        t->id = some_id(s);
        io_put_varint(&w, t->id);
        break;
    case 's':
        t->id = some_id(s);
        t->field = tr_rand((u16)(s->nfields + 2));
        if (other != NULL && strchr("sf", other->kind) != NULL && tr_rand(2))
            t->field = other->field;
        io_put_varint(&w, t->id);
        io_put_varint(&w, t->field);
        n = tr_rand(4) ? value(buf, 12) : 0;
        break;
    case 'p':
        t->field = tr_rand(4);
        io_put_varint(&w, (u32)strlen(keys[t->field]));
        io_puts(&w, keys[t->field]);
        n = tr_rand(4) ? value(buf, 12) : 0;
        break;
    default:
        t->field = tr_rand((u16)(s->nfields + (s->nfields < 7)));
        if (s->nfields > 2 && tr_rand(3) == 0)
            t->field = (u16)(s->nfields - 1);
        io_put_varint(&w, t->field);
        if (s->nfields <= 2 || t->field + 1 != s->nfields || tr_rand(2)) {
            gus_fmt(buf, sizeof buf, "%c%s:%u L%u", 'a' + t->field,
                    tr_rand(2) ? " text" : " memo", (unsigned)tr_rand(20),
                    (unsigned)tr_rand(50));
            n = (u16)strlen(buf);
        }
        break;
    }
    if (t->kind >= 'a') {
        t->empty = n == 0;
        io_put_varint(&w, n);
        io_write(&w, buf, n);
    }
    CHECK_EQ(w.err, GE_OK);
    return w.len;
}

/* The pairs that the design refuses, worked out from what was made. */
static int expect_refused(const What *a, const What *b)
{
    const int meet = a->id < b->id + b->n && b->id < a->id + a->n;
    const int adds = (a->kind == 'A' || a->kind == 'B') &&
                     (b->kind == 'A' || b->kind == 'B');

    return (adds && meet) || (a->kind == 'f' && b->kind == 'f') ||
           (a->field == b->field &&
            ((a->kind == 'f' && a->empty && b->kind == 's') ||
             (b->kind == 'f' && b->empty && a->kind == 's')));
}

static void begin(void **x, void **y)
{
    CHECK_EQ(xf_load(x, XF_FILE), GE_OK);
    CHECK_EQ(xf_load(y, XF_FILE), GE_OK);
    fresh = 6;
}

static void test_pairs(void)
{
    u8 a[OP], b[OP];
    u16 an, bn;
    What ta, tb;
    void *x, *y;
    long i, before = gt_fails, no = 0, several = 0, none = 0;
    int rc;

    tr_seed = 20270101UL;
    begin(&x, &y);
    for (i = 0; i < PAIRS && gt_fails == before; i++) {
        other = NULL;
        an = random_op((RecSet *)x, a, &ta);
        other = &ta;
        bn = random_op((RecSet *)y, b, &tb);
        rc = pair(a, an, 0, b, bn, DOC_JOIN);
        CHECK_EQ(rc, expect_refused(&ta, &tb) ? DOC_XF_REFUSE : GE_OK);
        if (rc != GE_OK) {
            no++;
            continue;                   /* from the same state */
        }
        CHECK_EQ(apply(x, a, an), GE_OK);
        CHECK_EQ(apply_got(x, 1), GE_OK);
        CHECK_EQ(apply(y, b, bn), GE_OK);
        CHECK_EQ(apply_got(y, 0), GE_OK);
        CHECK(equal(x, y));
        several += got_n[0] > 1 || got_n[1] > 1;
        none += got_n[0] == 0 || got_n[1] == 0;
        if (gt_fails != before) {
            got_n[0] = got_n[1] = 1;
            memcpy(got_op[0][0], a, got_len[0][0] = an);
            memcpy(got_op[1][0], b, got_len[1][0] = bn);
            printf("pair %ld: %s", i, got_text(0));
            printf(" against %s\n", got_text(1));
        }
        if (i % 1000 == 999) {
            CHECK_EQ(mem_check(), GE_OK);
            rec_type_destroy(x);
            rec_type_destroy(y);
            begin(&x, &y);
        }
    }
    printf("%ld pairs, %ld refused, in %ld one side became nothing, in %ld"
           " several\n", i, no, none, several);
    CHECK(no > 0 && none > 0 && (several > 0 || PAIRS < 1000));
    CHECK_EQ(mem_locks(), 0);
    rec_type_destroy(x);
    rec_type_destroy(y);
}

/* ---- lists ---- */

static u8 undo[2][7][2 * OP];  /* what takes back the operations of a side */
static u16 undo_len[2][7];
static int undo_n[2];

/* A list made on m one after the other, and done there. */
static void random_list(void *m, int side, DocOps *l)
{
    u8 op[OP];
    What t;
    u16 n;
    int k = tr_rand(7);

    undo_n[side] = 0;
    while (k-- > 0) {
        n = random_op((RecSet *)m, op, &t);
        CHECK_EQ(apply(m, op, n), GE_OK);
        if (full_n == 0)
            continue;                   /* nothing is sent then */
        CHECK_EQ(rec_type_invert(full, full_n, undo[side][undo_n[side]],
                                 2 * OP, &undo_len[side][undo_n[side]]),
                 GE_OK);
        undo_n[side]++;
        CHECK_EQ(doc_ops_add(l, op, n, 0), GE_OK);
    }
}

static void take_back(void *m, int side)
{
    while (undo_n[side]-- > 0)
        CHECK_EQ(rec_type_apply(m, undo[side][undo_n[side]],
                                undo_len[side][undo_n[side]]), GE_OK);
}

static void apply_list(void *m, const DocOps *l)
{
    const u8 *p, *op;
    u16 off = 0, n;
    u8 flags;

    if (l->n == 0)
        return;
    p = (const u8 *)mem_lock(l->h);
    while (off < l->len &&
           (off = doc_ops_at(p, l->len, off, &op, &n, &flags)) != 0)
        CHECK_EQ(apply(m, op, n), GE_OK);
    mem_unlock(l->h);
    CHECK_EQ(off, l->len);
}

static void note_list(int side, const DocOps *l)
{
    const u8 *p, *op;
    u16 off = 0, n;
    u8 flags;
    IoWr w;

    io_wr_mem(&w, (u8 *)was[side], sizeof was[side] - 1);
    if (l->n > 0) {
        p = (const u8 *)mem_lock(l->h);
        while ((off = doc_ops_at(p, l->len, off, &op, &n, &flags)) != 0)
            to_text(&w, op, n, flags);
        mem_unlock(l->h);
    }
    was[side][w.len] = 0;
}

static void test_lists(void)
{
    DocOps a = { 0, 0, 0 }, b = { 0, 0, 0 };
    void *x, *y;
    long i, before = gt_fails, no = 0;
    int rc;

    other = NULL;
    tr_seed = 19870101UL;
    begin(&x, &y);
    for (i = 0; i < LISTS && gt_fails == before; i++) {
        random_list(x, 0, &a);
        random_list(y, 1, &b);
        note_list(0, &a);
        note_list(1, &b);
        rc = doc_xf_lists(tr_type.transform, &a, &b, NULL);
        if (rc == DOC_XF_REFUSE) {
            no++;
            take_back(x, 0);
            take_back(y, 1);
        } else {
            CHECK_EQ(rc, GE_OK);
            apply_list(x, &b);
            apply_list(y, &a);
        }
        CHECK(equal(x, y));
        doc_ops_free(&a);
        doc_ops_free(&b);
        if (gt_fails != before)
            printf("lists %ld: %s\n  against %s\n%s\n", i, was[0], was[1],
                   tr_text(x, 0));
        if (i % 500 == 499) {
            rec_type_destroy(x);
            rec_type_destroy(y);
            begin(&x, &y);
        }
    }
    printf("%ld pairs of lists, %ld refused\n", i, no);
    CHECK(no > 0 && no < i);
    rec_type_destroy(x);
    rec_type_destroy(y);
    CHECK_EQ(mem_locks(), 0);
}

/* ---- grants ---- */

static Doc *new_doc(void)
{
    Doc *d = NULL;

    CHECK_EQ(doc_open(&d, &tr_type, NULL, DOC_CREATE, NULL), GE_OK);
    return d;
}

static int try_add(Doc *d, u32 *id)
{
    RecDraft *r;
    int rc;

    CHECK_EQ(rec_draft_new(&r, rec_of(d), REC_NONE), GE_OK);
    CHECK_EQ(rec_draft_set(r, F_NAME, "x"), GE_OK);
    rc = rec_draft_commit(d, r, 0, id);
    rec_draft_free(r);
    return rc;
}

static void test_grants(void)
{
    Doc *d = new_doc();
    RecSet *s = rec_of(d);
    u32 id;

    /* By itself a file gives the next one. */
    CHECK_EQ(tr_add(d, "a", "", 1, 0), 1);
    CHECK_EQ(tr_add(d, "b", "", 1, 0), 2);
    CHECK_EQ(rec_grant_left(s), 0);
    /* Attached, and nothing came yet. */
    rec_grant_only(s, 1);
    CHECK_EQ(try_add(d, &id), GE_NOIDS);
    CHECK_EQ(rec_count(s), 2);
    CHECK_EQ(rec_grant(s, 0, 5), GE_RANGE);
    CHECK_EQ(rec_grant(s, 5, 0), GE_RANGE);
    CHECK_EQ(rec_grant(s, REC_ID_LIMIT - 1, 2), GE_RANGE);
    CHECK_EQ(rec_grant(s, 1000, 3), GE_OK);
    CHECK_EQ(rec_grant(s, 1002, 3), GE_EXISTS);
    CHECK_EQ(rec_grant(s, 999, 2), GE_EXISTS);
    CHECK_EQ(rec_grant_left(s), 3);
    CHECK_EQ(tr_add(d, "c", "", 1, 0), 1000);
    /* Somebody else's record with a higher id, and one with a lower. */
    CHECK_EQ(doc_apply(d, (const u8 *)"A\377\377\3z", 5, 0), GE_OK);
    CHECK_EQ(doc_apply(d, (const u8 *)"A\50z", 3, 0), GE_OK);
    CHECK_EQ(s->next, 65536UL);
    CHECK_EQ(rec_grant_left(s), 2);
    CHECK_EQ(tr_add(d, "d", "", 1, 0), 1001);
    /* Taking back and doing again costs no more ids. */
    CHECK_EQ(doc_undo(d), GE_OK);
    CHECK_EQ(rec_grant_left(s), 1);
    CHECK_EQ(doc_redo(d), GE_OK);
    CHECK_EQ(rec_grant_left(s), 1);
    CHECK_EQ(rec_find(s, 1001) != REC_NONE, 1);
    /* What follows a range belongs to it. */
    CHECK_EQ(rec_grant(s, 1003, 2), GE_OK);
    CHECK_EQ(s->ngrants, 1);
    CHECK_EQ(rec_grant(s, 50, 1), GE_OK);
    CHECK_EQ(rec_grant(s, 60, 1), GE_OK);
    CHECK_EQ(rec_grant(s, 70, 1), GE_OK);
    CHECK_EQ(rec_grant(s, 80, 1), GE_TOOBIG);
    CHECK_EQ(rec_grant_left(s), 6);
    CHECK_EQ(tr_add(d, "e", "", 1, 0), 1002);
    CHECK_EQ(tr_add(d, "e", "", 1, 0), 1003);
    CHECK_EQ(tr_add(d, "e", "", 1, 0), 1004);
    CHECK_EQ(tr_add(d, "e", "", 1, 0), 50);
    /* An id that is in use in spite of all is passed over. */
    CHECK_EQ(doc_apply(d, (const u8 *)"A\74z", 3, 0), GE_OK);
    CHECK_EQ(rec_grant_left(s), 1);     /* used: it was 60 */
    CHECK_EQ(rec_grant(s, 1000, 2), GE_OK);
    CHECK_EQ(tr_add(d, "e", "", 1, 0), 70);
    CHECK_EQ(try_add(d, &id), GE_NOIDS);
    CHECK_EQ(rec_grant_left(s), 0);
    /* By itself again. */
    rec_grant_only(s, 0);
    CHECK_EQ(tr_add(d, "f", "", 1, 0), 65536UL);
    doc_discard(d);
}

static void test_bulk_grants(void)
{
    Doc *d = new_doc();
    RecSet *s = rec_of(d);
    RecDraft *r;
    RecBulk *b;
    u32 id, first = 0;
    u16 i;

    CHECK_EQ(rec_grant(s, 10, 3), GE_OK);
    CHECK_EQ(rec_grant(s, 200, 20), GE_OK);
    CHECK_EQ(rec_draft_new(&r, s, REC_NONE), GE_OK);
    CHECK_EQ(rec_draft_set(r, F_NAME, "x"), GE_OK);
    CHECK_EQ(rec_bulk_new(&b, d), GE_OK);
    /* All from the largest, also over a flush, and if more comes meanwhile. */
    for (i = 0; i < 20; i++) {
        CHECK_EQ(rec_bulk_add(b, r, 0, &id), GE_OK);
        CHECK_EQ(id, 200UL + i);
        if (i == 7)
            CHECK_EQ(rec_bulk_flush(b), GE_OK);
    }
    CHECK(!rec_bulk_fits(b, r));
    CHECK_EQ(rec_grant(s, 220, 2), GE_OK);
    CHECK_EQ(rec_bulk_add(b, r, 0, &id), GE_OK);
    CHECK_EQ(id, 220);
    CHECK_EQ(rec_bulk_add(b, r, 0, &id), GE_OK);
    /* Not from another range: whoever imports counts on ids without gaps. */
    CHECK_EQ(rec_bulk_add(b, r, 0, &id), GE_NOIDS);
    CHECK_EQ(rec_bulk_flush(b), GE_OK);
    rec_bulk_free(b);
    CHECK_EQ(rec_count(s), 22);
    CHECK_EQ(rec_grant_left(s), 3);
    CHECK_EQ(rec_bulk_new(&b, d), GE_OK);
    CHECK_EQ(rec_bulk_add(b, r, 0, &first), GE_OK);
    CHECK_EQ(first, 10);
    CHECK_EQ(rec_bulk_flush(b), GE_OK);
    rec_bulk_free(b);
    CHECK_EQ(rec_grant_left(s), 2);
    rec_draft_free(r);
    /* One that has an id in the middle already is refused as a whole. */
    CHECK_EQ(doc_apply(d, (const u8 *)"B\11x\ny\n", 6, 0), GE_RANGE);
    CHECK_EQ(rec_count(s), 23);
    CHECK_EQ(rec_grant_left(s), 2);
    doc_discard(d);
}

int main(int argc, char **argv)
{
    os_init(argc, argv);
    if (mem_init(160000UL, 120000UL, 0) != GE_OK)
        return 1;
    GT_RUN(test_table);
    GT_RUN(test_notes);
    GT_RUN(test_checksum);
    GT_RUN(test_bad);
    GT_RUN(test_bulk_full);
    GT_RUN(test_too_big);
    GT_RUN(test_pairs);
    GT_RUN(test_lists);
    GT_RUN(test_grants);
    GT_RUN(test_bulk_grants);
    CHECK_EQ(mem_used(), 0);
    mem_shutdown();
    os_shutdown();
    return GT_END();
}
