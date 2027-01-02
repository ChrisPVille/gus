/* xfrec.c -- writes sessions of several people in one document down, for the
 * conformance suite (docs/phase3/transform.md, 7). A tool of the host, run by
 * tools/xfsess.py; it leaves NAME.gxs in the current directory. Two kinds:
 *
 *     xfrec write 8812 3 60     the random session that t_xffuzz makes of these
 *                               numbers, as it happened: everything below is a copy
 *                               of that program, and what it calls goes through here
 *     xfrec hand [NAME...]      those written by hand, at the end of this file
 *
 * What an editor changes is taken where the document service hands it to the link,
 * in its bare form (the linker puts __wrap_doc_link_did and others in place of the
 * functions of these names). What came of each event is not written then:
 *
 *     xfrec fill FILE           plays what `xfsess.py` has made of a session and
 *                               prints that; xfsess.py writes it into the session
 *     xfrec play FILE           the same with the documents, for who reads it */
#define TC_RANDOM
#include "t_calc.h"
#include "t_rec.h"
#include "gustext.h"
#include "gusedit.h"
#include "ca_more.h"
#include "caop.h"
#include "gusdoc.h"
#include "doc_int.h"
#include "doclink.h"
#include <stdarg.h>
#include <stdlib.h>

static void rx_limit(DocSrv *s, u16 back, u16 mem);
static int rx_srv_msg(DocSrv *s, int no, const DocMsg *m);
static int rx_link_msg(Doc *d, const DocMsg *m);
static void rx_send(Doc *d);
static void rx_leave(DocSrv *s, int no);
static void rx_up(Doc *d);
static int rx_open(Doc **out, const DocType *type, const char *path, int flags,
                    DocOpenInfo *info);
static int rx_undo(Doc *d, int redo);
static int rx_save(Doc *d, const char *as);
static void rx_check(DocSrv *s);
static int rx_cmts(TxDoc *d, u16 first, u16 n);
static int rx_ids(RecSet *s, u32 first, u32 n);
static int rx_numbers(CaBook *b, const char *what, u16 first, u16 n);
static int rx_style(TxDoc *d, const char *name, int add);
static void rx_freed(void *p);

#define doc_srv_limit rx_limit
#define doc_srv_msg rx_srv_msg
#define doc_link_msg rx_link_msg
#define doc_link_send rx_send
#define doc_srv_leave rx_leave
#define doc_link_up rx_up
#define doc_open rx_open
#define doc_undo(d) rx_undo(d, 0)
#define doc_redo(d) rx_undo(d, 1)
#define doc_save_as(d, path) rx_save(d, path)
#define doc_save(d) rx_save(d, NULL)
#define doc_srv_check rx_check
#define tx_cmt_grant rx_cmts
#define rec_grant rx_ids
#define ca_grant rx_numbers
#define tx_style_id rx_style
#define mem_pfree rx_freed
#define main fuzz_main
int fuzz_main(int argc, char **argv);
#include "t_xffuzz.c"
#undef doc_srv_limit
#undef doc_srv_msg
#undef doc_link_msg
#undef doc_link_send
#undef doc_srv_leave
#undef doc_link_up
#undef doc_open
#undef doc_undo
#undef doc_redo
#undef doc_save_as
#undef doc_save
#undef doc_srv_check
#undef tx_cmt_grant
#undef rec_grant
#undef ca_grant
#undef tx_style_id
#undef mem_pfree
#undef main
#include "t_xfses.h"

/* ================= the file ================= */

static FILE *out;
static int beginning;               /* what comes is in everybody's document */

static void line(const char *fmt, ...)
{
    va_list a;

    if (out == NULL)
        return;
    va_start(a, fmt);
    vfprintf(out, fmt, a);
    va_end(a);
    fputc('\n', out);
}

static void hex(const char *head, const u8 *p, u16 n)
{
    u16 i;

    if (out == NULL)
        return;
    fprintf(out, "%s", head);
    for (i = 0; i < n; i++)
        fprintf(out, "%s%02x", i > 0 && i % 64 == 0 ? "\n+ " : "", p[i]);
    fputc('\n', out);
}

/* The bare form of a full operation. */
static void op_line(Doc *d, const char *head, const u8 *full, u16 n)
{
    static u8 bare[DOC_OP_MAX];
    u16 len = 0;

    CHECK_EQ(doc_type(d)->bare(full, n, bare, sizeof bare, &len), GE_OK);
    if (len > 0)
        hex(head, bare, len);
}

static int start_file(const char *name, const char *what, const char *type,
                      int clients)
{
    char path[40];

    sprintf(path, "%s.gxs", name);
    out = fopen(path, "w");
    if (out == NULL) {
        printf("cannot write %s\n", path);
        gt_fails++;
        return 0;
    }
    line("%%gus session %d", SES_VERSION);
    if (what != NULL)
        line("# %s", what);
    line("type %s", type);
    line("clients %d", clients);
    return 1;
}

static int client_of(const void *model)
{
    int c;

    for (c = 0; c < xf_n; c++)
        if (xf_c[c].d != NULL && doc_model(xf_c[c].d) == model)
            return c + 1;
    return 0;
}

/* ---- what the document service and the editors say ---- */

void __real_doc_link_did(Doc *d, u16 n, u32 off, int jflags, int origin);
void __wrap_doc_link_did(Doc *d, u16 n, u32 off, int jflags, int origin);
int __real_doc_cancel(Doc *d);
int __wrap_doc_cancel(Doc *d);

void __wrap_doc_link_did(Doc *d, u16 n, u32 off, int jflags, int origin)
{
    char head[20];

    if (origin == DOC_FROM_LOCAL && xf_who(d) < xf_n) {
        sprintf(head, "o %d %d ", xf_who(d) + 1,
                (jflags & JRF_JOIN ? DOC_JOIN : 0) |
                (jflags & JRF_NOUNDO ? DOC_NOUNDO : 0) |
                (jflags & JRF_DERIVED ? DOC_DERIVED : 0));
        op_line(d, head, doc_opfull, n);
    }
    __real_doc_link_did(d, n, off, jflags, origin);
}

int __wrap_doc_cancel(Doc *d)
{
    const int rc = __real_doc_cancel(d);

    if (rc == GE_OK && doc_link(d) != NULL && xf_who(d) < xf_n)
        line("c %d", xf_who(d) + 1);
    return rc;
}

/* A number of a grant is taken. */
static void number_line(const void *model, const char *what, u16 n)
{
    const int c = client_of(model);

    if (c > 0)
        line("number %d %s %u", c, what, n);
}

u16 __real_tx_cmt_new_id(const TxDoc *d);
u16 __wrap_tx_cmt_new_id(const TxDoc *d);
u16 __real_ca_grant_take(const CaBook *b, const char *what);
u16 __wrap_ca_grant_take(const CaBook *b, const char *what);

u16 __wrap_tx_cmt_new_id(const TxDoc *d)
{
    const u16 n = __real_tx_cmt_new_id(d);

    number_line(d, "cmt", n);
    return n;
}

u16 __wrap_ca_grant_take(const CaBook *b, const char *what)
{
    const u16 n = __real_ca_grant_take(b, what);

    number_line(b, what, n == CA_NO_NUMBER ? 0 : n);
    return n;
}

/* ================= a random session ================= */

static const DocMsg *latest;         /* the one that was given to somebody last */

static int client_no(int no)
{
    int c;

    for (c = 0; c < xf_n && xf_c[c].no != no; c++)
        ;
    return c + 1;
}

static void rx_freed(void *p)
{
    latest = NULL;
    mem_pfree(p);
}

static void rx_limit(DocSrv *s, u16 back, u16 mem)
{
    line("limit %u %u", back, mem);
    doc_srv_limit(s, back, mem);
}

static int rx_srv_msg(DocSrv *s, int no, const DocMsg *m)
{
    const int c = client_no(no), rc = doc_srv_msg(s, no, m);
    const XfMail *q = xf_c[c - 1].in;

    while (q != NULL && q->next != NULL)
        q = q->next;
    line("d %d%s", c, m == latest ? " again" : q != NULL &&
         q->m.kind == DOC_M_NAK && q->m.why == GE_PERM ? " role" : "");
    latest = m;
    return rc;
}

static int rx_link_msg(Doc *d, const DocMsg *m)
{
    if (m->kind != DOC_M_CHECK)
        line("r %d%s", xf_who(d) + 1, m == latest ? " again" : "");
    latest = m;
    return doc_link_msg(d, m);
}

static void rx_send(Doc *d)
{
    const int was = doc_link(d)->flying;

    doc_link_send(d);
    if (!was && doc_link(d)->flying)
        line("s %d", xf_who(d) + 1);
}

static void rx_leave(DocSrv *s, int no)
{
    line("v %d", client_no(no));
    doc_srv_leave(s, no);
}

static void rx_up(Doc *d)
{
    line("m %d", xf_who(d) + 1);
    doc_link_up(d);
}

static int rx_open(Doc **d, const DocType *type, const char *path, int flags,
                    DocOpenInfo *info)
{
    if (flags & DOC_NORECOVER)          /* a copy of the server's: cN.ext */
        line("a %d", path[1] - '0' + 1);
    return doc_open(d, type, path, flags, info);
}

static int rx_undo(Doc *d, int redo)
{
    line("%c %d", redo ? 'y' : 'u', xf_who(d) + 1);
    return redo ? doc_redo(d) : doc_undo(d);
}

static int rx_save(Doc *d, const char *as)
{
    if (d != xf_d && xf_who(d) < xf_n)
        line("f %d%s", xf_who(d) + 1, as != NULL ? " as" : "");
    return as != NULL ? doc_save_as(d, as) : doc_save(d);
}

static void rx_check(DocSrv *s)
{
    line("q");
    line("= %08lx",
         (unsigned long)xf->type->checksum(doc_model(xf_d)));
    doc_srv_check(s);
}

static int rx_cmts(TxDoc *d, u16 first, u16 n)
{
    line("grant %d cmt %u %u", client_of(d), first, first + n - 1);
    return tx_cmt_grant(d, first, n);
}

static int rx_ids(RecSet *s, u32 first, u32 n)
{
    int c;

    for (c = 0; c < xf_n && rec_of(xf_c[c].d) != s; c++)
        ;
    line("grant %d rec %ld %ld", c + 1, (long)first, (long)(first + n - 1));
    return rec_grant(s, first, n);
}

static int rx_numbers(CaBook *b, const char *what, u16 first, u16 n)
{
    line("grant %d %s %u %u", client_of(b), what, first, first + n - 1);
    return ca_grant(b, what, first, n);
}

static int rx_style(TxDoc *d, const char *name, int add)
{
    const int before = tx_style_count(d), id = tx_style_id(d, name, add);

    if (tx_style_count(d) != before && (beginning || client_of(d) > 0))
        line("w %d %d %s", client_of(d), id, name);
    return id;
}

static const XfType *fuzzed;

static void base_heard(void *ctx, Doc *d, const u8 *op, u16 n, int origin)
{
    op_line(d, "b 0 ", op, n);
}

static void rx_begins(Doc *d)
{
    FILE *const f = out;

    /* Once: for the server, which comes first. */
    beginning = xf_d == NULL;
    if (beginning)
        CHECK_EQ(doc_listen(d, base_heard, NULL), GE_OK);
    else
        out = NULL;
    fuzzed->begin(d);
    if (beginning)
        doc_unlisten(d, base_heard, NULL);
    beginning = 0;
    out = f;
}

static int record(const char *type, u32 seed, int clients, int steps)
{
    static XfType t;
    u32 sum;

    fuzzed = type_of(type);
    t = *fuzzed;
    t.begin = rx_begins;
    xf = &t;
    if (!start_file("random", NULL, type, clients))
        return 1;
    sum = xf_session(seed, clients, steps);
    if (xf_bad) {                   /* as far as it came */
        line("q");
        line("= ?");
    }
    fclose(out);
    out = NULL;
    printf("checksum %08lx\n", (unsigned long)sum);
    return xf_bad || gt_fails > 0;
}

#include "xfhand.h"

static int play(const char *path, int loud)
{
    static u8 bytes[32768];
    FILE *f = fopen(path, "rb");
    const u16 n = f == NULL ? 0 : (u16)fread(bytes, 1, sizeof bytes, f);

    if (f != NULL)
        fclose(f);
    ses.loud = loud;
    ses.writing = !loud;
    return ses_play(path, bytes, n) && gt_fails == 0 ? 0 : 1;
}

int main(int argc, char **argv)
{
    int rc;

    setvbuf(stdout, NULL, _IOLBF, 1024);
    CHECK_EQ(mem_init(HEAP, HEAP / 2, 0), GE_OK);
    (void)fuzz_main;
    if (argc >= 2 && strcmp(argv[1], "hand") == 0)
        return hand(argc - 2, argv + 2);
    if (argc == 3) {
        rc = play(argv[2], strcmp(argv[1], "play") == 0);
        mem_shutdown();
        return rc;
    }
    if (argc == 5) {
        rc = record(argv[1], (u32)atol(argv[2]), atoi(argv[3]), atoi(argv[4]));
        mem_shutdown();
        return rc;
    }
    printf("xfrec TYPE SEED CLIENTS STEPS | xfrec hand [NAME...]\n");
    return 2;
}
