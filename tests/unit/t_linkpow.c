/* t_linkpow.c -- power failures while a document is attached to a server
 * (docs/formats/gj.md, "Shared documents"). In random sessions the files of one
 * client, and those of the server, are copied as they would be found if the machine
 * had stopped then, also with less of the journal; the copy is opened, and has to be
 * the document as it was after one of the changes, whoever made that. Also: what
 * is on the disk of a document that is not attached stays as it was. */
#include "gustext.h"
#include "gusedit.h"
#include "t_xf.h"

#ifdef GUS_HOST
#define SESSIONS 40
#define STEPS 80
#define CUTS 12
#else
#define SESSIONS 2
#define STEPS 40
#define CUTS 2
#endif
#define REVS 2000

static u8 op[DOC_OP_MAX];
/* Of the two that are looked at: the client 0, and the server. */
static u32 sum_at[2][REVS];
static u32 looked, back_cut;
static int others_last;             /* the last change of client 0 was not his */

static int which(const Doc *d)
{
    return d == xf_d ? 1 : d == xf_c[0].d ? 0 : -1;
}

static void heard(void *ctx, Doc *d, const u8 *p, u16 n, int origin)
{
    const int i = which(d);

    CHECK(doc_revision(d) < REVS);
    if (i == 0)
        others_last = origin == DOC_FROM_REMOTE;
    if (i >= 0 && doc_revision(d) < REVS)
        sum_at[i][doc_revision(d)] = doc_type(d)->checksum(doc_model(d));
}

/* ================= a text that changes ================= */

static void begin(Doc *d)
{
    CHECK_EQ(doc_listen(d, heard, NULL), GE_OK);
}

static void grant(Doc *d) { }
static void show(Doc *d) { }
static void took(int c) { }
static int others(Doc *d, int who, int after) { return 1; }
static int sound(Doc *d) { return 1; }
static u32 whole(Doc *d) { return 1; }

static void change(Doc *d, int who)
{
    const TxDoc *t = (const TxDoc *)doc_model(d);
    const u32 len = tx_len(t->text);
    u32 pos = xf_rnd((u16)len);
    u8 s[8];
    u16 i, n = (u16)(1 + xf_rnd(7));

    for (i = 0; i < n; i++)
        s[i] = (u8)('a' + xf_rnd(26));
    if (xf_rnd(3) == 0 && pos + n < len)
        n = tx_op_delete(op, sizeof op, pos, n);
    else if (xf_rnd(5) == 0)
        n = tx_op_prop(op, sizeof op, "title", xf_name[who]);
    else
        n = tx_op_insert(op, sizeof op, pos, s, n, 0);
    CHECK_EQ(doc_apply(d, op, n, xf_rnd(3) == 0 ? DOC_JOIN : 0), GE_OK);
}

static const XfType type = {
    "write", &ed_doctype_write, begin, grant, change, others, whole, sound,
    took, show
};

/* ================= the copies ================= */

static void copy(const char *from, const char *to, u32 most)
{
    static u8 buf[1024];
    OsFile f = os_open(from, OS_RD), g;
    i16 n;

    os_remove(to);
    if (f < 0)
        return;
    g = os_open(to, OS_WR | OS_CREATE | OS_TRUNC);
    CHECK(g >= 0);
    while (most > 0 &&
           (n = os_read(f, buf, (u16)GUS_MIN(most, sizeof buf))) > 0) {
        CHECK_EQ(os_write(g, buf, (u16)n), n);
        most -= (u32)n;
    }
    os_close(f);
    os_close(g);
}

static void side(char *buf, const char *path, char c)
{
    CHECK_EQ(os_path_sidecar(buf, GUS_PATH_MAX, path, c), GE_OK);
}

/* The emulator of the DOS tests keeps written bytes to itself, until no bytes are
 * written (as in t_doctoy.h). */
static void to_disk(Doc *d)
{
    CHECK_EQ(jr_write(&d->j), GE_OK);
    if (os_names_83())
        CHECK_EQ(os_truncate(d->j.f, d->j.size), GE_OK);
}

/* The journal of a document with the first `most` bytes of it: what it says. */
static void look(Doc *d, u32 most)
{
    char from[GUS_PATH_MAX], to[GUS_PATH_MAX];
    DocOpenInfo info;
    Doc *x;
    u32 rev;
    const int i = which(d);

    looked++;
    copy(doc_path(d), "copy.gw", 0xFFFFFFFFUL);
    side(from, doc_path(d), 'j');
    side(to, "copy.gw", 'j');
    copy(from, to, most);
    memset(&info, 0, sizeof info);
    CHECK_EQ(doc_open(&x, &ed_doctype_write, "copy.gw", 0, &info), GE_OK);
    CHECK(!info.journal_dropped);
    rev = doc_revision(x);
    CHECK(rev < REVS && rev <= doc_revision(d));
    if (rev < REVS)
        CHECK_EQ(doc_type(x)->checksum(doc_model(x)), sum_at[i][rev]);
    /* A revision of the server at the end is fetched once more. */
    if (most >= d->j.size && (i != 0 || !others_last))
        CHECK_EQ(rev, doc_revision(d));
    /* It can be worked on, and attached, if it is not yet. */
    CHECK(doc_link(x) == NULL);
    CHECK_EQ(doc_undo(x) == GE_OK || !doc_can_undo(x), 1);
    doc_discard(x);
    os_remove("copy.gw");
    os_remove(to);
}

static void power_fails(Doc *d)
{
    u32 end, safe;
    int i;

    to_disk(d);
    end = d->j.size;
    look(d, end);
    /* What was there when the file was saved is on the disk. */
    safe = GUS_MAX(d->sess_start, d->snap_end);
    for (i = 1; i < CUTS; i++)
        look(d, safe + xf_rnd((u16)(end - safe + 1)));
}

static void sessions(void)
{
    u32 seed;
    int i;

    xf = &type;
    for (seed = 1; seed <= SESSIONS && gt_fails == 0; seed++) {
        xf_state = seed * 7919;
        xf_base = seed;
        xf_strict = 1;
        CHECK(xf_open(2));
        sum_at[1][doc_revision(xf_d)] =
            doc_type(xf_d)->checksum(doc_model(xf_d));
        CHECK_EQ(doc_save_as(xf_c[0].d, "n0.gw"), GE_OK);
        sum_at[0][doc_revision(xf_c[0].d)] = sum_at[1][doc_revision(xf_d)];
        for (i = 0; i < STEPS && gt_fails == 0; i++) {
            /* Not one that gets the document anew: other revisions. */
            if (doc_link(xf_c[0].d)->state == DOC_S_LOST)
                break;
            if (xf_rnd(25) == 0)
                xf_refuse = GE_PERM;
            switch (xf_rnd(9)) {
            case 0: case 1: case 2:
                change(xf_c[xf_rnd(2)].d, xf_rnd(2));
                break;
            case 3: case 4:
                xf_send(xf_rnd(2));
                break;
            case 5:
                if (xf_rnd(6) == 0 && xf_c[0].up)
                    xf_break(0);
                else if (!xf_c[0].up)
                    xf_mend(0);
                xf_server_step();
                break;
            case 6:
                xf_undo(xf_rnd(2), xf_rnd(3) == 0);
                break;
            case 7:
                xf_client_step(1);
                break;
            default:
                xf_client_step(0);
                break;
            }
            if (xf_rnd(4) == 0)
                power_fails(xf_c[0].d);
            if (xf_rnd(8) == 0)
                power_fails(xf_d);
            if (xf_rnd(20) == 0)
                CHECK_EQ(doc_save(xf_rnd(2) ? xf_d : xf_c[0].d), GE_OK);
        }
        xf_refuse = 0;
        xf_close();
    }
    printf("%ld copies\n", (long)looked);
}

/* While the work after the clean point is taken back: each part of that. */
static void t_back(void)
{
    u32 from, at;
    Doc *d;
    int i;

    xf = &type;
    xf_strict = 1;
    CHECK(xf_open(1));
    d = xf_c[0].d;
    CHECK_EQ(doc_save_as(d, "n0.gw"), GE_OK);
    for (i = 0; i < 6; i++) {
        CHECK_EQ(doc_apply(d, op, tx_op_insert(op, sizeof op, 0,
                           (const u8 *)"abc", 3, 0), 0), GE_OK);
        CHECK_EQ(doc_apply(d, op, tx_op_delete(op, sizeof op, 1, 1),
                           DOC_JOIN), GE_OK);
    }
    CHECK_EQ(jr_write(&d->j), GE_OK);
    from = d->j.size;
    xf_send(0);
    xf_refuse = GE_PERM;
    xf_server_step();
    xf_client_step(0);
    CHECK_EQ(tx_len(((const TxDoc *)doc_model(d))->text), 1);
    to_disk(d);
    for (at = from; at <= d->j.size; at += GUS_MAX(1, CUTS / 4)) {
        look(d, at);
        back_cut++;
    }
    CHECK(back_cut > 30);
    xf_close();
}

/* The header of a journal: version 3 until the document is attached. */
static int version_of(const char *path)
{
    char side_path[GUS_PATH_MAX];
    u8 b[6];
    OsFile f;

    side(side_path, path, 'j');
    f = os_open(side_path, OS_RD);
    CHECK(f >= 0);
    CHECK_EQ(os_read(f, b, 6), 6);
    os_close(f);
    return b[4];
}

static void t_version(void)
{
    Doc *d;

    CHECK_EQ(doc_open(&d, &ed_doctype_write, NULL, DOC_CREATE, NULL), GE_OK);
    CHECK_EQ(doc_save_as(d, "a.gw"), GE_OK);
    CHECK_EQ(doc_apply(d, op, tx_op_insert(op, sizeof op, 0, (const u8 *)"abc",
                       3, 0), DOC_DERIVED), GE_OK);
    CHECK_EQ(doc_save(d), GE_OK);
    CHECK_EQ(version_of("a.gw"), 3);
    CHECK_EQ(doc_link_open(d, &xf_cl_host, &xf_c[0], 1, 0), GE_OK);
    to_disk(d);
    CHECK_EQ(version_of("a.gw"), 4);
    CHECK_EQ(doc_save_as(d, "b.gw"), GE_OK);
    CHECK_EQ(version_of("b.gw"), 4);
    CHECK_EQ(version_of("a.gw"), 4);
    doc_link_close(d);
    CHECK_EQ(doc_apply(d, op, tx_op_insert(op, sizeof op, 0, (const u8 *)"d", 1,
                       0), 0), GE_OK);
    CHECK_EQ(doc_save(d), GE_OK);
    doc_close(d);
    /* It opens as any other, and goes on as what it is. */
    CHECK_EQ(doc_open(&d, &ed_doctype_write, "b.gw", 0, NULL), GE_OK);
    CHECK_EQ(version_of("b.gw"), 4);
    CHECK_EQ(tx_len(((const TxDoc *)doc_model(d))->text), 5);
    xf_forget(d);
    CHECK_EQ(doc_open(&d, &ed_doctype_write, "a.gw", 0, NULL), GE_OK);
    xf_forget(d);
}

int main(void)
{
    setvbuf(stdout, NULL, _IOLBF, 1024);
    CHECK_EQ(mem_init(300000UL, 120000UL, 0), GE_OK);
    GT_RUN(t_version);
    GT_RUN(t_back);
    GT_RUN(sessions);
    CHECK_EQ(mem_check(), GE_OK);
    mem_shutdown();
    return GT_END();
}
