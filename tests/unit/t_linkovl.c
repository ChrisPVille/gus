/* t_linkovl.c -- what an attached document (docs/phase3/transform.md, 5.4) loads on
 * DOS: with its window open and somebody else at work in it, too, a typed key loads
 * no section of the overlay area once it is warm, and a batch of the others loads few.
 * The program has the objects and the sections of GUS.EXE (tools/mk/ovl.mk). On
 * the other targets it only does the same things.
 *
 * The other one has a document of his own, attached as well: what he would send goes
 * into the window as if a server had passed it on. */
#include "gtest.h"
#include "tui_dt.h"
#include "app_int.h"
#include "appprint.h"
#include "ed_int.h"
#include "doc_int.h"
#include "doclink.h"
#include "wr_int.h"
#include "ca_ui.h"
#include "cd_int.h"
#include "gusedit.h"
#include "apppeers.h"
#ifdef GUS_DOS
#include <dos.h>
#endif

static const GusModule last_module = {
    NULL, NULL, NULL, NULL, NULL, NULL, NULL
};
const GusModule *const gus_modules[] = {
    &write_module, &calc_module, &cards_module, &last_module
};

/* ================= counting ================= */

#ifdef GUS_DOS
/* The table of the overlay manager (src/main/main.c). It seeks in the program to
 * the section that it loads: each such call is counted. */
typedef struct {
    u16 flags, relocs, at, seg, paras, file;
    u32 pos;
} Ovl;
#define OVL_HEAD 10
extern u8 __far _OVLTAB__[];
extern u8 __far _OVLTABEND__[];

#define KEPT 64
static u16 loads, loaded[KEPT];
static void (__interrupt __far *dos_was)(void);

static void __interrupt __far dos_call(union INTPACK r)
{
    const Ovl __far *o;
    u32 pos;
    u16 i;

    if (r.w.ax == 0x4200) {
        pos = (u32)r.w.cx << 16 | r.w.dx;
        o = (const Ovl __far *)(_OVLTAB__ + OVL_HEAD);
        for (i = 0; (const u8 __far *)(o + i) < _OVLTABEND__; i++)
            if (o[i].pos == pos) {
                if (loads < KEPT)
                    loaded[loads] = i;
                loads++;
                break;
            }
    }
    _chain_intr(dos_was);
}

static void count_begin(void)
{
    dos_was = _dos_getvect(0x21);
    _dos_setvect(0x21, (void (__interrupt __far *)(void))dos_call);
}

static void count_end(void)
{
    _dos_setvect(0x21, dos_was);
}
#else
static u16 loads;

static void count_begin(void) { }
static void count_end(void) { }
#endif

static int verbose;

/* What was done since loads = 0. most: in one of them. */
static void tell(const char *what, u16 all, u16 most, int times)
{
    u16 i;

    printf("  %-44s %3u in %d, at most %u", what, all, times, most);
#ifdef GUS_DOS
    for (i = 0; verbose && i < GUS_MIN(all, KEPT); i++)
        printf(" %u", loaded[i]);
#else
    (void)i;
#endif
    printf("\n");
}

/* ================= the two documents ================= */

enum { WRITE, CALC, CARDS };

static Doc *mine, *theirs;
static u32 clock;
static int attached;                /* asked here, doc_link() would load a section */
static u32 had;                     /* the last batch of his own that came */
/* What the other one has sent: made before anything is counted, since what he does
 * is not done on this machine. */
#define WARM 24
#define TIMES 24
#define POSTS (WARM + TIMES)
static struct {
    DocOps ops, names;
    u32 seq;
} post[POSTS];
static int posts;

static int send_mine(void *ctx, Doc *d, const DocMsg *m)
{
    (void)ctx;
    (void)d;
    if (m->kind == DOC_M_OP)
        had = m->seq;
    return GE_OK;
}

static int send_theirs(void *ctx, Doc *d, const DocMsg *m)
{
    (void)ctx;
    (void)d;
    if (m->kind == DOC_M_OP) {
        post[posts].seq = m->seq;
        CHECK_EQ(doc_ops_append(&post[posts].ops, &m->ops), GE_OK);
        CHECK_EQ(doc_ops_append(&post[posts].names, &m->names), GE_OK);
    }
    return GE_OK;
}

static void told(void *ctx, Doc *d, const DocTold *t)
{
    (void)ctx;
    (void)d;
    CHECK(t->what == DOC_L_NOTE);
}

static const DocHost my_host = { send_mine, told };
static const DocHost their_host = { send_theirs, told };

static void answer(Doc *d, int kind, u32 seq)
{
    DocMsg m;

    memset(&m, 0, sizeof m);
    m.kind = (u8)kind;
    m.rev = doc_link(d)->srv_rev + 1;
    m.seq = seq;
    m.who = "";
    CHECK_EQ(doc_link_msg(d, &m), GE_OK);
}

/* The other one changes something, and the batch is ready. */
static void they_change(int type, int i)
{
    static u8 o[300];
    CaEdit ed;
    FmCell at;
    u16 n;

    doc_undo_break(theirs);
    if (type == WRITE) {
        n = tx_op_insert(o, sizeof o, 2 + (u32)i, (const u8 *)"z", 1, 0);
        CHECK_EQ(doc_apply(theirs, o, n, 0), GE_OK);
    } else if (type == CALC) {
        ca_begin(&ed, theirs);
        at.sheet = ((CaBook *)doc_model(theirs))->order[0];
        at.row = (u16)(2 + i % 8);
        at.col = 3;
        CHECK_EQ(ca_type(&ed, &at, i & 1 ? "17" : "=B2+1", NULL), GE_OK);
        CHECK_EQ(ca_end(&ed), GE_OK);
    } else {
        CHECK_EQ(rec_set(theirs, 2, 1, i & 1 ? "Grace" : "G.", 0), GE_OK);
    }
    doc_link_send(theirs);
    answer(theirs, DOC_M_ACK, post[posts].seq);
    posts++;
}

/* It comes; the window shows it. */
static void it_comes(int i)
{
    DocMsg m;

    memset(&m, 0, sizeof m);
    m.kind = DOC_M_REMOTE;
    m.rev = doc_link(mine)->srv_rev + 1;
    m.who = "bob";
    m.ops = post[i].ops;
    m.names = post[i].names;
    CHECK_EQ(doc_link_msg(mine, &m), GE_OK);
    tk_drain();
}

/* The next tick, which sends what was typed, and the answer. */
static void tick(int answered)
{
    doc_tick(mine, clock += 110);
    tk_drain();
    if (answered && attached && doc_link(mine)->flying)
        answer(mine, DOC_M_ACK, had);
}

/* ================= keys ================= */

static const char *entry;            /* typed in Calc, each in the next cell below; */
                                    /* NULL: numbers of three digits */

#define FORMULA "=B2"
#define FUNCTION "=MAX(B2,B3)"
/* The texts of the helper for functions are 19 KB. They and what an Enter needs do not
 * lie in the area together (docs/phase0/dosfit.md, "Ninth pass"), so each of the two
 * entries in a spell brings 8 sections if the helper opens; 2 more in an attached
 * document. It opens after a pause only: who types on, and pauses behind the whole
 * formula, loads nothing. */
#define TYPED 0
#define FUNCTIONS 16
#define LINKED 4

static void key(int type, int i)
{
    int k;

    if (type == WRITE) {
        tk_type((u16)(i % 7 == 6 ? ' ' : 'a' + i % 26));
    } else if (type == CALC) {
        k = i % (entry != NULL ? (int)strlen(entry) + 1 : 4);
        tk_type((u16)(entry == NULL ? (k == 3 ? SK_ENTER : '1' + i % 9)
                      : entry[k] ? (u8)entry[k] : SK_ENTER));
    } else {
        tk_type((u16)(i & 1 ? SK_UP : SK_DOWN));
    }
}

typedef struct Count {
    u16 all, most;
} Count;

static void one_more(Count *c, u16 before)
{
    c->all = (u16)(c->all + loads - before);
    c->most = GUS_MAX(c->most, (u16)(loads - before));
}

static void allowed(const char *what, u16 n, u16 limit)
{
    gt_checks++;
    if (n > limit) {
        printf("%s: %u loads, %u allowed\n", what, n, limit);
        gt_fails++;
    }
}

/* What to do in a spell. */
#define KEYS 1
#define BATCHES 2               /* of the others */
#define PAUSES 4                /* the clock ticks between any two keys */
#define LAST 8                  /* only before the Enter of an entry */
#define LOOK 16                 /* only behind the name of a function */

/* More than a second passes, as it does for a user at any place between two keys:
 * the tick of the windows comes, and then idle work. The clock of this test moves
 * here and nowhere else (STILL in tools/rig/dosrun.sh), so each run is the same. */
static void pass(void)
{
#ifdef GUS_DOS
    const u32 from = os_ticks();
    union REGS r;

    /* Not os_sleep(), which is in a section that no key needs. */
    while (os_ticks() - from < 1100) {
        r.w.ax = 0x1680;
        int86(0x2F, &r, &r);
    }
#endif
    tk_drain();
}

static int pauses(int with, int i)
{
    const int n = entry == NULL ? 0 : i % ((int)strlen(entry) + 1);

    return entry != NULL && ((with & LAST && entry[n] == '\0') ||
                             (with & LOOK && entry[n] == '('));
}

/* with: KEYS, BATCHES and when he pauses. The keys and the batches may load `most` and
 * `limit` sections, all together. Returns what the keys loaded. */
static u16 spell(int type, const char *what, int with, u16 most, u16 limit)
{
    Count k, b;
    int i;
    u16 was;

    memset(&k, 0, sizeof k);
    b = k;
    for (i = 0; i < WARM + TIMES; i++) {
        if (i == WARM) {
            memset(&k, 0, sizeof k);
            b = k;
            loads = 0;
        }
        if (with & KEYS) {
            was = loads;
            if (with & PAUSES || pauses(with, i))
                pass();
            key(type, i);
            tick(1);
            one_more(&k, was);
        }
        if (with & BATCHES) {
            was = loads;
            it_comes(i);
            one_more(&b, was);
        }
    }
    if (with & KEYS)
        tell(what, k.all, k.most, TIMES);
    if (with & BATCHES)
        tell(with & KEYS ? "  and the batches" : what, b.all, b.most, TIMES);
    allowed(what, k.all, most);
    allowed("batches", b.all, limit);
    return k.all;
}

/* Three colleagues, whose marks are on the lines where he works. */
static DocPres *pres;

static void colleagues(int type)
{
    static const u32 at[3][5] = {
        { 3, 5, 0, 0, 0 }, { 1, 3, 1, 2, 2 }, { 2, 0, 0, 0, 0 }
    };
    u8 buf[25];
    DocPeer *p;
    DocPlace *next;
    LkMsg m;
    u16 n;
    int i, k;

    for (i = 0; i < 3; i++) {
        memset(&m, 0, sizeof m);
        m.u.who.here = 1;
        m.u.who.slot = (u8)(i + 2);
        m.u.who.mark = (u8)('B' + i);
        m.u.who.name.p = (const u8 *)"bob";
        m.u.who.name.n = 3;
        CHECK_EQ(doc_pres_who(&pres, mine, 1, &m), GE_OK);
        memset(&m, 0, sizeof m);
        for (k = n = 0; k < 5; k++)
            CHECK_EQ(lk_num_put(at[type][k] + (k == 1 && type == CALC ? i : 0), buf,
                                sizeof buf, &n), GE_OK);
        m.u.presence.slot = (u8)(i + 2);
        m.u.presence.count = type == CALC ? 5 : 2;
        m.u.presence.at.p = buf;
        m.u.presence.at.n = n;
        doc_pres_came(pres, mine, &m);
    }
    k = 0;
    for (p = doc_peers(mine); p != NULL; p = p->next, k++) {
        next = p->shown.next;
        p->shown = p->at;
        p->shown.next = next;
    }
    CHECK_EQ(k, 3);
    tui_win_invalidate(tui_win_active(), 0, 0, 0, 0);
    tk_drain();
}

static void write_text(const char *path, const char *const *lines)
{
    OsFile f = os_open(path, OS_WR | OS_CREATE | OS_TRUNC);

    CHECK(f >= 0);
    for (; *lines != NULL; lines++)
        os_write(f, *lines, (u16)strlen(*lines));
    os_close(f);
}

static void session(int type, u16 limit)
{
    static const char *const text[] = {
        "%gus write 1\n", "@p One paragraph of some words that is long enough to "
        "be broken into two lines on the screen.\n", "@p Another one.\n",
        "@h2 A heading\n", "@p And the last.\n", NULL
    };
    static const char *const book[] = {
        "%gus rec 1\n", "%schema cards\n", "%sort name given\n",
        "%field name text:18 Last name\n", "%field given text:14 First name\n",
        "%field phone text:14 Phone\n", "%next 4\n",
        "@1\tBabbage\tCharles\t020\n", "@2\tHopper\tGrace\t555\n",
        "@3\tLovelace\tAda\t0002\n", NULL
    };
    static const char *const names[3][3] = {
        { "Write", "a.gw", "b.gw" }, { "Calc", "a.gc", "b.gc" },
        { "Cards", "a.grf", "b.grf" }
    };
    int i;

    printf("%s\n", names[type][0]);
    CHECK(tk_open_mem(80, 25));
    app_apply_look();
    app_print_init();
    CHECK_EQ(app_module_use(gus_modules[type]), GE_OK);
    for (i = 1; i < 3 && type != CALC; i++)
        write_text(names[type][i], type == WRITE ? text : book);
    if (type == CALC) {
        static const char *const empty[] = { "%gus calc 1\n", "%sheet 1 One\n", NULL };

        for (i = 1; i < 3; i++)
            write_text(names[type][i], empty);
    }
    CHECK_EQ(app_open(names[type][1]), GE_OK);
    tk_drain();
    mine = type == WRITE ? wr_docs->doc : type == CALC ? ca_docs->doc
        : cd_wins->book->doc;
    clock = os_ticks();
    (void)spell(type, "keys, a document of one's own", KEYS, 0, 0);
    (void)spell(type, "the same, a tick between any two", KEYS | PAUSES, 0, 0);
    if (type == CALC) {
        /* B brings the help for the functions that begin with it. All of that lies in
         * the area together. */
        entry = FORMULA;
        (void)spell(type, "formulas, a document of one's own", KEYS, 0, 0);
        (void)spell(type, "the same, a tick between any two", KEYS | PAUSES, 0, 0);
        entry = FUNCTION;
        (void)spell(type, "functions, a document of one's own", KEYS, TYPED, 0);
        (void)spell(type, "the same, a pause before Enter", KEYS | LAST, TYPED, 0);
        (void)spell(type, "the same, a pause behind the name", KEYS | LOOK, FUNCTIONS, 0);
        (void)spell(type, "the same, a pause between any two", KEYS | PAUSES, FUNCTIONS, 0);
        entry = NULL;
    }

    /* One that both have from the same file. */
    CHECK_EQ(doc_save(mine), GE_OK);
    while (doc_idle(mine))
        ;
    CHECK_EQ(doc_open(&theirs, doc_type(mine), names[type][2], DOC_NORECOVER,
                      NULL), GE_OK);
    CHECK_EQ(doc_link_open(mine, &my_host, NULL, 0, 0), GE_OK);
    CHECK_EQ(doc_link_open(theirs, &their_host, NULL, 0, 0), GE_OK);
    attached = 1;
    for (i = 0; i < POSTS; i++)
        they_change(type, i);
    (void)spell(type, "keys, attached", KEYS, 0, 0);
    (void)spell(type, "the same, a tick between any two", KEYS | PAUSES, 0, 0);
    (void)spell(type, "batches of others", BATCHES, 0, limit);
    (void)spell(type, "keys between batches of others", KEYS | BATCHES, 0, limit);
    (void)spell(type, "the same, a tick between any two", KEYS | BATCHES | PAUSES, 0, limit);
    if (type == CALC) {
        entry = FORMULA;
        (void)spell(type, "formulas, attached", KEYS, 0, 0);
        (void)spell(type, "the same, a tick between any two", KEYS | PAUSES, 0, 0);
        entry = FUNCTION;
        (void)spell(type, "functions, attached", KEYS, TYPED, 0);
        (void)spell(type, "the same, a pause before Enter", KEYS | LAST, TYPED, 0);
        (void)spell(type, "the same, a pause behind the name", KEYS | LOOK,
                    FUNCTIONS + LINKED, 0);
        (void)spell(type, "the same, a pause between any two", KEYS | PAUSES,
                    FUNCTIONS + LINKED, 0);
        entry = NULL;
    }
    doc_pres_host = app_peers_host;
    colleagues(type);
    (void)spell(type, "keys, with three colleagues there", KEYS, 0, 0);
    (void)spell(type, "the same, a tick between any two", KEYS | PAUSES, 0, 0);
    if (type == CALC) {
        entry = FORMULA;
        (void)spell(type, "formulas, with three colleagues", KEYS, 0, 0);
        entry = NULL;
    }
    doc_pres_end(&pres, mine);
    doc_pres_host = NULL;
    for (i = 0; i < POSTS; i++) {
        doc_ops_free(&post[i].ops);
        doc_ops_free(&post[i].names);
    }
    posts = 0;
    doc_link_close(theirs);
    doc_discard(theirs);
    doc_link_close(mine);
    attached = 0;
    if (type == CARDS) {
        cd_wins->book->drop = 1;
        cd_wins->book->drop_rev = doc_revision(mine);
    }
    app_print_drop();
    tk_close();
    ed_clip_clear();
    app_reset();
}

int main(int argc, char **argv)
{
    /* A field of a card brings up to eight sections: the file and the list are
     * read again. Nobody waits for that. */
    static const u16 limits[3] = { 0, 0, 10 * TIMES };
    int i;

    dt_main(argc, argv);
    verbose = argc > 1 && strcmp(argv[1], "-v") == 0;
    count_begin();
    for (i = 0; i < 3; i++)
        session(i, limits[i]);
    count_end();
    tk_end();
    return GT_END();
}
