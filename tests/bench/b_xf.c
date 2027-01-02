/* b_xf.c -- cost of changing one document together (docs/phase3/transform.md, 5):
 * clients and a server in one process, as in the tests (t_xf.h), without a line
 * between them. Cycles of the CMMC-68 at 8 MHz.
 *
 *     make build/cmmc/bench/b_xf, then run it with tools/rig/simrun.py in a
 *     directory that can be written.
 *
 * On DOS the numbers are instructions, if an emulator counts them: it is asked for
 * the count at port E0h (the low half, and keeps the high one for E2h). emu2 as it
 * is does not, and the numbers are nonsense there.
 *
 * What the server sends is copied for each client, as it would be for a line; what
 * that costs is a row of its own. */
#ifdef __NetBSD__
#define _NETBSD_SOURCE
#endif
#ifdef __linux__
#define _GNU_SOURCE
#endif
#include "t_xfses.h"
#include <time.h>
#ifdef GUS_DOS
#include <conio.h>
#endif

#ifdef GUS_DOS
#define HEAP 250000UL
#define TIMES 20
#define UNIT "instructions"
#else
#define HEAP 2000000UL
#define TIMES 100
#define UNIT "cycles"
#endif

enum { WRITE, CALC, RECORDS };

/* ================= the clock ================= */

static u32 now(void)
{
#ifdef GUS_DOS
    u32 lo = inpw(0xE0);

    return lo | (u32)inpw(0xE2) << 16;
#else
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (u32)ts.tv_sec * 8000000UL + (u32)(ts.tv_nsec / 1000) * 8;
#endif
}

typedef struct Sum {
    u32 all, most, n;
    u32 mem;                    /* the most that was taken for a while */
} Sum;

static u32 since, clock_cost, mem_was;

static void start(void)
{
    mem_peak_reset();
    mem_was = mem_used();
    since = now();
}

static void stop(Sum *s)
{
    u32 t = now() - since;

    t = t > clock_cost ? t - clock_cost : 0;
    s->all += t;
    s->most = GUS_MAX(s->most, t);
    s->n++;
    s->mem = GUS_MAX(s->mem, mem_peak() - mem_was);
}

static void show(const char *what, const Sum *s)
{
    printf("  %-46s %9lu %9lu %7lu\n", what,
           (unsigned long)(s->n ? s->all / s->n : 0), (unsigned long)s->most,
           (unsigned long)s->mem);
    fflush(stdout);
}

static void head(const char *what)
{
    printf("\n%-48s %9s %9s %7s\n", what, UNIT, "most", "memory");
}

/* ================= documents and changes ================= */

/* What everybody begins with: 40 paragraphs of 59 characters; 200 cells, of them
 * 40 formulas; 50 records. */
static void begin(Doc *d)
{
    static u8 o[1024];
    static char line[64];
    CaEdit ed;
    FmCell at;
    u16 n, i;

    if (xf == &ses_types[WRITE] || doc_type(d) == &ed_doctype_write) {
        memset(line, 'x', 59);
        line[59] = '\n';
        for (i = 0; i < 40; i++) {
            n = tx_op_add_insert(o, 0, sizeof o, (const u8 *)line, 59, 0);
            n = tx_op_add_insert(o, n, sizeof o, (const u8 *)"\n", 1, 0);
            CHECK_EQ(doc_apply(d, o, n, 0), GE_OK);
        }
    } else if (doc_type(d) == &ca_doctype) {
        CaBook *b = (CaBook *)doc_model(d);

        ca_begin(&ed, d);
        at.sheet = b->order[0];
        for (i = 0; i < 200; i++) {
            at.row = (u16)(i / 5);
            at.col = (u8)(i % 5);
            (void)ca_type(&ed, &at, i % 5 == 4 ? "=A1+B2*3" : "12", NULL);
        }
        CHECK_EQ(ca_end(&ed), GE_OK);
    } else {
        for (i = 0; i < 50; i++)
            (void)tr_add(d, "Somebody", "Anna", i, 0);
    }
}

/* One change, each time at the same place, so that the work is the same.
 * l: a letter; p: a paragraph of 600 characters; c: a cell; f: a formula; r: a row
 * above them; s: a field of a record. */
static void change(Doc *d, int what, int who)
{
    static u8 o[1024], text[600];
    static u8 turn[XF_CLIENTS]; /* never what is there already */
    CaEdit ed;
    FmCell at;
    u16 n;
    int odd = ++turn[who] & 1;

    doc_undo_break(d);
    switch (what) {
    case 'l':
    case 'p':
        memset(text, 'a' + who, sizeof text);
        text[0] = '\n';
        n = tx_op_add_retain(o, 0, sizeof o, 300 + 300UL * (u32)who);
        if (what == 'l') {
            n = tx_op_add_insert(o, n, sizeof o, text + 1, 1, 0);
        } else {
            n = tx_op_add_insert(o, n, sizeof o, text + 1, 599, 0);
            n = tx_op_add_insert(o, n, sizeof o, text, 1, 0);
        }
        CHECK_EQ(doc_apply(d, o, n, 0), GE_OK);
        break;
    case 'c':
    case 'f':
    case 'r':
        ca_begin(&ed, d);
        at.sheet = ((CaBook *)doc_model(d))->order[0];
        at.row = (u16)(20 + 2 * who);
        at.col = 2;
        if (what == 'r')
            ca_shift(&ed, at.sheet, 0, 0, 10, 1);
        else
            (void)ca_type(&ed, &at, what == 'f'
                          ? (odd ? "=A30+B2*3" : "=A30+B2*4")
                          : odd ? "345" : "346", NULL);
        CHECK_EQ(ca_end(&ed), GE_OK);
        break;
    case 's':
        CHECK_EQ(rec_set(d, 20 + (u32)who, F_GIVEN, odd ? "Maria" : "Mary",
                         0), GE_OK);
        break;
    }
}

static XfType types[3];

static void open_all(int type, int clients)
{
    types[type] = ses_types[type];
    types[type].begin = begin;
    xf = &types[type];
    xf_strict = 1;
    xf_refuse = 0;
    xf_state = xf_base = 1;
    (void)xf_open(clients);
}

/* One message at the server, at client c. */
static void serve(Sum *s)
{
    XfMail *q = xf_take(&xf_to);

    start();
    (void)doc_srv_msg(xf_s, xf_c[q->c].no, &q->m);
    if (s != NULL)
        stop(s);
    xf_drop(q);
}

static void take(int c, Sum *s)
{
    XfMail *q = xf_take(&xf_c[c].in);

    start();
    CHECK_EQ(doc_link_msg(xf_c[c].d, &q->m), GE_OK);
    if (s != NULL)
        stop(s);
    xf_drop(q);
}

static void rest(void)
{
    int c;

    while (xf_to != NULL)
        serve(NULL);
    for (c = 0; c < xf_n; c++)
        while (xf_c[c].in != NULL)
            take(c, NULL);
}

/* ================= the measurements ================= */

/* `one` and `two` are changed at the same time; the server has that of `one`
 * first. */
static void pair(int type, const char *what, int one, int two)
{
    Sum key, sent, first, second, remote, ack, over;
    int i;

    memset(&key, 0, sizeof key);
    sent = first = second = remote = ack = over = key;
    open_all(type, 2);
    for (i = 0; i < TIMES && !xf_bad; i++) {
        change(xf_c[0].d, one, 0);
        xf_send(0);
        start();
        change(xf_c[1].d, two, 1);
        stop(&key);
        start();
        xf_send(1);
        stop(&sent);
        serve(&first);
        serve(&second);
        take(1, &remote);               /* while his own is under way */
        take(1, &ack);
        take(0, NULL);
        take(0, &over);                 /* and with nothing of his own */
        rest();
    }
    xf_same();
    xf_close();
    head(what);
    show("the change itself, attached", &key);
    show("sending it", &sent);
    show("server: a batch on the newest revision", &first);
    show("server: a batch that has not seen one", &second);
    show("client: a batch, own one under way", &remote);
    show("client: a batch, nothing under way", &over);
    show("client: his own is acknowledged", &ack);
}

/* The change in a document of one's own. */
static void alone(int type, const char *what, int k)
{
    Sum s;
    Doc *d;
    int i;

    memset(&s, 0, sizeof s);
    types[type] = ses_types[type];
    types[type].begin = begin;
    xf = &types[type];
    d = xf_empty();
    CHECK_EQ(doc_save_as(d, "alone"), GE_OK);
    for (i = 0; i < TIMES; i++) {
        start();
        change(d, k, 1);
        stop(&s);
    }
    xf_forget(d);
    show(what, &s);
}

/* All have typed at the same time. */
static void crowd(int type, int k, const char *what)
{
    static const int many[3] = { 2, 3, 5 };
    char name[60];
    Sum s;
    int i, j, c;

    for (j = 0; j < 3; j++) {
        memset(&s, 0, sizeof s);
        open_all(type, many[j]);
        for (i = 0; i < TIMES && !xf_bad; i++) {
            for (c = 0; c < many[j]; c++) {
                change(xf_c[c].d, k, c);
                xf_send(c);
            }
            for (c = 0; c < many[j]; c++)
                serve(&s);
            rest();
        }
        xf_same();
        xf_close();
        gus_fmt(name, sizeof name, "%s, %d clients", what, many[j]);
        show(name, &s);
    }
}

/* Client 1 has been away for `n` batches. */
static void came_back(int n, int from_file)
{
    Sum srv, cl;
    int i;

    memset(&srv, 0, sizeof srv);
    cl = srv;
    open_all(WRITE, 2);
    if (from_file)
        doc_srv_limit(xf_s, DOC_SRV_BACK, 1);
    xf_break(1);
    for (i = 0; i < n; i++) {
        change(xf_c[0].d, 'l', 0);
        xf_send(0);
        rest();
    }
    change(xf_c[1].d, 'l', 1);
    xf_mend(1);
    while (xf_to != NULL && xf_to->m.kind != DOC_M_CATCHUP)
        serve(NULL);
    if (xf_to != NULL)
        serve(&srv);
    while (xf_c[1].in != NULL)
        take(1, &cl);
    xf_quiet();
    xf_same();
    xf_close();
    srv.n = 1;
    cl.n = cl.n ? 1 : 0;
    show(from_file ? "server: 100 batches, from the journal"
                   : "server: 100 batches, from memory", &srv);
    show("client: all of them, one change of his own", &cl);
}

static void undo(int n)
{
    char name[60];
    Sum s;
    int i, j;

    memset(&s, 0, sizeof s);
    open_all(WRITE, 2);
    for (j = 0; j < 10 && !xf_bad; j++) {
        change(xf_c[1].d, 'l', 1);
        xf_send(1);
        rest();
        for (i = 0; i < n; i++) {
            change(xf_c[0].d, 'l', 0);
            xf_send(0);
            rest();
        }
        start();
        CHECK_EQ(doc_undo(xf_c[1].d), GE_OK);
        stop(&s);
        xf_quiet();
    }
    xf_same();
    xf_close();
    gus_fmt(name, sizeof name, "undo, %d changes of others above it", n);
    show(name, &s);
}

/* What the parts hold while nothing happens. */
static void holds(void)
{
    static const char *const name[3] = { "a text", "a workbook", "records" };
    u32 was;
    int type, c;

    printf("\n%-48s %9s %9s\n", "Bytes held at rest", "attached", "server");
    for (type = 0; type < 3; type++) {
        u32 link, srv;
        Doc *d;
        DocSrv *s;

        types[type] = ses_types[type];
        types[type].begin = begin;
        xf = &types[type];
        xf_n = 1;
        memset(xf_c, 0, sizeof xf_c);
        d = xf_empty();
        CHECK_EQ(doc_save_as(d, "server"), GE_OK);
        was = mem_used();
        CHECK_EQ(doc_srv_open(&s, d, &xf_sv_host, NULL, 0), GE_OK);
        srv = mem_used() - was;
        xf_s = s;
        xf_d = d;
        xf_c[0].no = -1;
        xf_c[0].d = xf_empty();
        CHECK_EQ(doc_save_as(xf_c[0].d, "client"), GE_OK);
        was = mem_used();
        xf_attach(0, 0);
        link = mem_used() - was;
        printf("  %-46s %9lu %9lu\n", name[type], (unsigned long)link,
               (unsigned long)srv);
        for (c = 0; c < TIMES; c++) {
            change(xf_c[0].d, type == WRITE ? 'l' : type == CALC ? 'c' : 's', 0);
            xf_send(0);
            rest();
        }
        printf("  %-46s %9lu\n", "  after as many changes of his own",
               (unsigned long)(mem_used() - was));
        xf_used = mem_used();
        doc_srv_close(s);
        xf_forget(xf_c[0].d);
        xf_forget(d);
    }
}

int main(void)
{
    Sum s;
    DocMsg m;
    DocOps l;
    XfMail *q;
    int i;

    setvbuf(stdout, NULL, _IOLBF, 1024);
    CHECK_EQ(mem_init(HEAP, HEAP / 2, 0), GE_OK);
    memset(&s, 0, sizeof s);
    for (i = 0; i < 200; i++) {
        start();
        stop(&s);
    }
    clock_cost = s.all / s.n;
    printf("the clock itself: %lu, taken off\n", (unsigned long)clock_cost);

    head("A change in a document of one's own");
    alone(WRITE, "a letter", 'l');
    alone(WRITE, "a paragraph of 600 characters", 'p');
    alone(CALC, "a cell", 'c');
    alone(CALC, "a row put in", 'r');
    alone(RECORDS, "a field", 's');

    pair(WRITE, "Text: a letter against a letter", 'l', 'l');
    pair(WRITE, "Text: a letter against a paragraph", 'p', 'l');
    pair(WRITE, "Text: a paragraph against a letter", 'l', 'p');
    pair(CALC, "Calc: a cell against a cell", 'c', 'c');
    pair(CALC, "Calc: a formula against a row put in", 'r', 'f');
    pair(CALC, "Calc: a row put in against a cell", 'c', 'r');
    pair(RECORDS, "Records: a field against a field", 's', 's');

    head("The server, a batch of each at the same time");
    crowd(WRITE, 'l', "a letter");
    crowd(CALC, 'c', "a cell");
    crowd(RECORDS, 's', "a field");

    head("Coming back after 100 batches of a letter");
    came_back(100, 0);
    came_back(100, 1);

    head("Undo of a letter");
    undo(0);
    undo(10);
    undo(50);

    /* What the copy of a message costs, which is in the figures of the server. */
    memset(&s, 0, sizeof s);
    memset(&m, 0, sizeof m);
    memset(&l, 0, sizeof l);
    (void)doc_ops_add(&l, (const u8 *)"12345678", 8, 0);
    m.ops = l;
    m.who = "ann";
    for (i = 0; i < TIMES; i++) {
        q = NULL;
        start();
        xf_put(&q, &m, 0);
        stop(&s);
        xf_drop(q);
    }
    doc_ops_free(&l);
    head("In the figures of the server");
    show("a copy of a message for the line", &s);

    holds();
    CHECK_EQ(mem_check(), GE_OK);
    mem_shutdown();
    return GT_END();
}
