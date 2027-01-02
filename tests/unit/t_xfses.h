/* t_xfses.h -- plays a recorded session: what several people did to one document,
 * step by step, and what came of each step (docs/phase3/transform.md, 7). The server
 * and the clients are those of t_xf.h. tools/xfsess.py makes the bytes that are
 * played from a file tests/data/xf/NAME.gxs; its format is described there and in
 * 7.1. Numbers have their high byte first. */
#ifndef T_XFSES_H
#define T_XFSES_H

#define TC_RANDOM
#include "t_calc.h"
#include "t_rec.h"
#include "gustext.h"
#include "gusedit.h"
#include "t_xf.h"

#define SES_VERSION 1

/* Events. A client is a byte, 1 to XF_CLIENTS. */
#define SES_END 0
#define SES_BASE 'b'        /* flags, n (2), op: everybody begins with this */
#define SES_WORD 'w'        /* client (0: everybody), number, n, name: of a style */
#define SES_GRANT 'g'       /* client, n, what, first (4), last (4) */
#define SES_LEFT 'i'        /* client, n, what, count (4): numbers not used */
#define SES_NUMBER 'k'      /* client, n, what, number (4): his editor takes the next
                             * one of a grant; not for records, 0: none left */
#define SES_LIMIT 'l'       /* batches (2), bytes (2): doc_srv_limit() */
#define SES_OP 'o'          /* client, flags, n (2), op: an editor's change */
#define SES_CANCEL 'c'      /* client: the editor takes its last step back */
#define SES_SEND 's'        /* client */
#define SES_SERVE 'd'       /* client (0: whose is first), SES_HOW_* */
#define SES_TAKE 'r'        /* client, SES_HOW_* */
#define SES_UNDO 'u'        /* client */
#define SES_REDO 'y'        /* client */
#define SES_LOST 'v'        /* client: his line breaks, with all that is on it */
#define SES_BACK 'm'        /* client: there is a line again */
#define SES_ANEW 'a'        /* client: gets a copy of the server's document */
#define SES_SAVE 'f'        /* client, 1: under another name */
#define SES_QUIET 'q'       /* everything is delivered */
#define SES_SUM '='         /* checksum (4) of all replicas */
#define SES_NOTES 'n'       /* client, count (2): notes so far */
#define SES_BACKS 'x'       /* client, count (2): times taken back so far */
#define SES_AGAIN 'z'       /* a second session with the same beginning */
#define SES_SAID '>'        /* n, n bytes: what came of the event before */

#define SES_HOW_PLAIN 0
#define SES_HOW_AGAIN 1     /* the last message once more */
#define SES_HOW_ROLE 2      /* the server refuses it for the role */

/* What came of an event: each 4 bytes, one of these, client, value (2). For what a
 * client was told it is SES_TOLD + DOC_L_*. */
#define SES_TAKEN 1         /* revision */
#define SES_REFUSED 2       /* DocMsg.why, errors positive; 0: the transform */
#define SES_STALE 3
#define SES_HAD 4           /* it was taken before, as revision */
#define SES_JOINED 5        /* revision */
#define SES_NOTHING 6       /* nothing to undo or redo */
#define SES_TOLD 16         /* NOTE: CRC of its texts; BACK: steps + 256 * why */
#define SES_SAID_MAX 252

static struct {
    const char *name;
    const u8 *base, *end;       /* what begin() makes */
    u16 event;                  /* its number, for messages */
    u8 said[SES_SAID_MAX];
    u16 nsaid;
    XfMail *last;               /* the last message, for SES_HOW_AGAIN */
    int last_c;                 /* whose; -1: the server had it */
    int writing;                /* says what came instead of comparing it */
    int loud;
} ses;

static void ses_fail(const char *what, int c, long n)
{
    printf("session %s, event %u: ", ses.name, ses.event);
    xf_fail(what, c, n);
}

static void ses_say(int what, int c, u32 value)
{
    u8 *p = ses.said + ses.nsaid;

    if (ses.nsaid + 4 > SES_SAID_MAX) {
        ses_fail("too much comes of this", c, what);
        return;
    }
    p[0] = (u8)what;
    p[1] = (u8)(c + 1);
    gus_put16(p + 2, (u16)value);
    ses.nsaid = (u16)(ses.nsaid + 4);
}

static u32 ses_crc(u32 crc, const char *s)
{
    return gus_crc32(crc, (const u8 *)s, (u16)(strlen(s) + 1));
}

static void ses_told(void *ctx, Doc *d, const DocTold *t)
{
    u32 v = 0;

    if (t->note != NULL) {
        v = ses_crc(t->note->what, t->note->who);
        v = ses_crc(ses_crc(v, t->note->where), t->note->of);
        v = ses_crc(v, t->note->was);
        if (ses.loud)
            printf("    client %d is told %d: %s %s of %s, was %s\n",
                   (int)((XfClient *)ctx - xf_c) + 1, t->note->what,
                   t->note->who, t->note->where, t->note->of, t->note->was);
    } else if (t->what == DOC_L_BACK) {
        v = t->steps + ((u32)t->why << 8);
    }
    ses_say(SES_TOLD + t->what, (int)((XfClient *)ctx - xf_c), v & 0xFFFF);
}

/* ================= the types ================= */

/* A style gets the number that it had when the session was recorded. */
static void ses_word(Doc *d, const u8 *p)
{
    char name[40];

    memcpy(name, p + 2, p[1]);
    name[p[1]] = '\0';
    if (tx_style_id((TxDoc *)doc_model(d), name, 1) != p[0])
        ses_fail("a style has another number", -1, p[0]);
}

/* Applies a recorded change. Cells name the version of the formula code, which the
 * Lite edition, so DOS, has another one of (transform.md, 1.6.4): here they get that
 * of this program. So formulas in sessions may only have functions of the first table
 * (fmfunc.c), whose numbers are the same everywhere; the checksums show if not. */
static int ses_apply(Doc *d, const u8 *op, u16 n, int flags)
{
    u8 *copy;
    int rc;

    if (doc_type(d) != &ca_doctype || (op[0] & 7) != CO_CELLS || n < 4)
        return doc_apply(d, op, n, flags);
    copy = (u8 *)mem_palloc(n);
    if (copy == NULL)
        return GE_NOMEM;
    memcpy(copy, op, n);
    gus_put16(copy + 2, fm_code_version());
    rc = doc_apply(d, copy, n, flags);
    mem_pfree(copy);
    return rc;
}

static void ses_begin(Doc *d)
{
    const u8 *p = ses.base;
    int rc;

    while (p < ses.end) {
        if (p[0] == SES_WORD) {
            ses_word(d, p + 2);
            p += 4 + p[3];
        } else {
            rc = ses_apply(d, p + 4, gus_get16(p + 2), p[1]);
            if (rc != GE_OK)
                ses_fail("a change at the beginning", -1, rc);
            p += 4 + gus_get16(p + 2);
        }
    }
}

static void ses_none(Doc *d) { }
static void ses_change(Doc *d, int who) { }
static int ses_others(Doc *d, int who, int after) { return 1; }
static void ses_took(int c) { }
static u32 ses_whole(Doc *d) { return doc_type(d)->checksum(doc_model(d)); }

static int ses_text_sound(Doc *d)
{
    const TxDoc *t = (const TxDoc *)doc_model(d);
    const u32 len = tx_len(t->text);
    TxComment c;
    int i;

    if (tx_check(t->text) != GE_OK || tx_char(t->text, len - 1) != '\n')
        return 0;
    for (i = 0; tx_cmt_get(t, i, &c) == GE_OK; i++)
        if (c.parent == 0 &&
            (c.from > c.to || c.to > (c.flags & TXC_FMT ? len : len - 1)))
            return 0;
    return 1;
}

static int ses_calc_sound(Doc *d)
{
    CaBook *b = (CaBook *)doc_model(d);
    u16 i;

    for (i = 0; i < b->nsheets; i++)
        if (ca_st_check(&ca_sheet(b, b->order[i])->st) != GE_OK)
            return 0;
    return 1;
}

static int ses_rec_sound(Doc *d) { return 1; }

static const XfType ses_types[3] = {
    { "write", &ed_doctype_write, ses_begin, ses_none, ses_change, ses_others,
      ses_whole, ses_text_sound, ses_took, ses_none },
    { "calc", &ca_doctype, ses_begin, ses_none, ses_change, ses_others,
      ses_whole, ses_calc_sound, ses_took, ses_none },
    { "records", &tr_type, ses_begin, ses_none, ses_change, ses_others,
      ses_whole, ses_rec_sound, ses_took, ses_none }
};

/* Numbers first to last for client c; what: as in ca_grant(), else anything. */
static int ses_grant(int c, const char *what, u32 first, u32 last)
{
    void *m = doc_model(xf_c[c].d);

    return xf == &ses_types[0]
        ? tx_cmt_grant((TxDoc *)m, (u16)first, (u16)(last - first + 1))
        : xf == &ses_types[1]
        ? ca_grant((CaBook *)m, what, (u16)first, (u16)(last - first + 1))
        : rec_grant(rec_of(xf_c[c].d), first, last - first + 1);
}

static u32 ses_left(int c, const char *what)
{
    void *m = doc_model(xf_c[c].d);

    return xf == &ses_types[0] ? tx_cmt_grant_left((TxDoc *)m)
        : xf == &ses_types[1] ? ca_grant_left((CaBook *)m, what)
        : rec_grant_left(rec_of(xf_c[c].d));
}

static u32 ses_number(int c, const char *what)
{
    void *m = doc_model(xf_c[c].d);
    const u16 n = xf == &ses_types[0] ? tx_cmt_new_id((TxDoc *)m)
        : xf == &ses_types[1] ? ca_grant_take((CaBook *)m, what) : 0;

    return n == CA_NO_NUMBER ? 0 : n;
}

/* ================= the steps ================= */

static void ses_forget_last(void)
{
    if (ses.last != NULL)
        xf_drop(ses.last);
    ses.last = NULL;
}

/* The server takes a message of client c, or whosever is first (-1). */
static void ses_serve(int c, int how)
{
    XfMail **at = &xf_to, *q;
    const DocMsg *m;
    u32 was;
    int rc;

    if (how == SES_HOW_AGAIN) {
        if (ses.last == NULL || ses.last_c >= 0) {
            ses_fail("no message to have once more", c, 0);
            return;
        }
    } else {
        while (*at != NULL && c >= 0 && (*at)->c != c)
            at = &(*at)->next;
        if (*at == NULL) {
            ses_fail("there is no message for the server", c, 0);
            return;
        }
        ses_forget_last();
        ses.last = xf_take(at);
        ses.last_c = -1;
    }
    q = ses.last;
    c = q->c;
    was = doc_srv_rev(xf_s);
    xf_refuse = how == SES_HOW_ROLE ? GE_PERM : 0;
    rc = doc_srv_msg(xf_s, xf_c[c].no, &q->m);
    if (rc != GE_OK)
        ses_fail("the server", c, rc);
    if (xf_refuse != 0)
        ses_fail("nobody asked for the role", c, 0);
    xf_refuse = 0;
    /* His answer is the last of what he got. */
    for (q = xf_c[c].in; q != NULL && q->next != NULL; q = q->next)
        ;
    if (q == NULL) {
        ses_fail("the server gave no answer", c, 0);
        return;
    }
    m = &q->m;
    if (m->kind == DOC_M_ACK)
        ses_say(doc_srv_rev(xf_s) != was ? SES_TAKEN : SES_HAD, c, m->rev);
    else if (m->kind == DOC_M_NAK)
        ses_say(SES_REFUSED, c, (u32)(m->why < 0 ? -m->why : 0));
    else if (m->kind == DOC_M_STALE)
        ses_say(SES_STALE, c, m->rev);
    else if (m->kind == DOC_M_JOINED)
        ses_say(SES_JOINED, c, m->rev);
    else
        ses_fail("another answer", c, m->kind);
}

/* Client c takes his next message. */
static void ses_take(int c, int how)
{
    int rc;

    if (how == SES_HOW_AGAIN ? ses.last == NULL || ses.last_c != c
                             : xf_c[c].in == NULL) {
        ses_fail("there is no message for the client", c, 0);
        return;
    }
    if (how != SES_HOW_AGAIN) {
        ses_forget_last();
        ses.last = xf_take(&xf_c[c].in);
        ses.last_c = c;
    }
    rc = doc_link_msg(xf_c[c].d, &ses.last->m);
    if (rc != GE_OK)
        ses_fail("a message", c, rc);
}

/* His line breaks. */
static void ses_lose(int c)
{
    XfMail **at = &xf_to;

    while (*at != NULL)
        if ((*at)->c == c)
            xf_drop(xf_take(at));
        else
            at = &(*at)->next;
    while (xf_c[c].in != NULL)
        xf_drop(xf_take(&xf_c[c].in));
    doc_srv_leave(xf_s, xf_c[c].no);
    xf_c[c].up = 0;
    doc_link_down(xf_c[c].d);
}

/* He gets a copy of the server's document. */
static void ses_anew(int c)
{
    if (xf_c[c].up)
        ses_lose(c);
    xf_anew(c);
}

static void ses_undo(int c, int redo)
{
    const int rc = redo ? doc_redo(xf_c[c].d) : doc_undo(xf_c[c].d);

    if (rc == GE_NOTFOUND)
        ses_say(SES_NOTHING, c, 0);
    else if (rc != GE_OK)
        ses_fail(redo ? "redo" : "undo", c, rc);
}

/* As in 7.1: until nobody has anything that the others do not. */
static void ses_quiet(void)
{
    int c, busy = 1, rounds = 0;
    DocLink *l;

    while (busy && !xf_bad) {
        busy = 0;
        for (c = 0; c < xf_n; c++) {
            if (doc_link(xf_c[c].d)->state == DOC_S_LOST)
                ses_anew(c);
            if (!xf_c[c].up)
                xf_mend(c);
            while (xf_c[c].in != NULL && !xf_bad)
                ses_take(c, SES_HOW_PLAIN);
            doc_link_send(xf_c[c].d);
        }
        while (xf_to != NULL && !xf_bad)
            ses_serve(-1, SES_HOW_PLAIN);
        for (c = 0; c < xf_n; c++) {
            l = doc_link(xf_c[c].d);
            if (xf_c[c].in != NULL || l->state != DOC_S_SYNCED || l->buf.n > 0)
                busy = 1;
        }
        if (++rounds > 100)
            ses_fail("does not come to rest", -1, 0);
    }
}

/* Everybody has the same, and the server finds that, too. */
static u32 ses_same(void)
{
    const u32 sum = ses_whole(xf_d);
    int c;

    if (!xf->sound(xf_d))
        ses_fail("the server's document is damaged", -1, 0);
    doc_srv_check(xf_s);
    for (c = 0; c < xf_n && !xf_bad; c++) {
        gt_checks++;
        if (xf_c[c].in == NULL || xf_c[c].in->m.kind != DOC_M_CHECK)
            ses_fail("a checksum while messages are under way", c, 0);
        else if (doc_link(xf_c[c].d)->srv_rev != doc_srv_rev(xf_s))
            ses_fail("another revision", c, 0);
        else if (ses_whole(xf_c[c].d) != sum)
            ses_fail("another document than the server's", c, 0);
        else if (!xf->sound(xf_c[c].d))
            ses_fail("his document is damaged", c, 0);
        else
            ses_take(c, SES_HOW_PLAIN);
    }
    ses_forget_last();
    return sum;
}

static void ses_save(int c, int as)
{
    char path[16];
    int rc;

    gus_fmt(path, sizeof path, "n%d.%s", c, xf->type->ext);
    doc_history_limit(xf_c[c].d, 200);
    rc = as ? doc_save_as(xf_c[c].d, path) : doc_save(xf_c[c].d);
    while (doc_idle(xf_c[c].d))
        ;
    if (rc != GE_OK)
        ses_fail("cannot save", c, rc);
}

static void ses_open(const char *name, int type, int clients)
{
    ses.name = name;
    ses.event = 0;
    ses.nsaid = 0;
    xf = &ses_types[type];
    xf_strict = 1;
    xf_refuse = 0;
    xf_state = 1;
    xf_told = ses_told;
    (void)xf_open(clients);
}

static void ses_close(void)
{
    ses_forget_last();
    xf_close();
}

/* ================= playing ================= */

#ifdef GUS_HOST
/* What a document looks like, for who reads a session. */
static void ses_print(Doc *d)
{
    const TxDoc *t = (const TxDoc *)doc_model(d);
    TxComment c;
    u32 pos;
    int i;
    u8 k;

    if (xf != &ses_types[0]) {
        IoWr w;
        static u8 text[30000];

        io_wr_mem(&w, text, sizeof text);
        if (doc_write(d, &w, 0) == GE_OK)
            printf("%.*s", (int)w.len, text);
        return;
    }
    printf("    \"");
    for (pos = 0; pos + 1 < tx_len(t->text); pos++) {
        k = tx_char(t->text, pos);
        printf("%c", k == '\n' ? '|' : k);
    }
    printf("\"\n    attributes:");
    for (pos = 0; pos < tx_len(t->text); pos++)
        printf(" %x", tx_attr(t->text, pos));
    printf("\n");
    for (i = 0; tx_cmt_get(t, i, &c) == GE_OK; i++)
        printf("    comment %u of %u, flags %x, %ld-%ld, %s: %s\n", c.id,
               c.parent, c.flags, (long)c.from, (long)c.to, c.author, c.text);
    for (i = 0; i < tx_prop_count(t); i++)
        printf("    %s=%s\n", tx_prop_key(t, i), tx_prop_value(t, i));
}
#endif

/* Plays one. Returns 1 if all came as it was recorded. */
static int ses_play(const char *name, const u8 *p, u16 len)
{
    const u8 *end = p + len, *base = p + 3, *next, *op;
    const int type = p[1], clients = p[2];
    char what[20];
    u32 v;
    u16 k, n;
    int c, rc, began = 0;

    if (len < 4 || p[0] != SES_VERSION || type > 2 || clients < 1 ||
        clients > XF_CLIENTS) {
        printf("session %s: no session of version %d\n", name, SES_VERSION);
        gt_fails++;
        return 0;
    }
    for (p = base; p[0] == SES_BASE || (p[0] == SES_WORD && p[1] == 0); began++)
        p += p[0] == SES_WORD ? 4 + p[3] : 4 + gus_get16(p + 2);
    ses.base = base;
    ses.end = p;
    ses_open(name, type, clients);
    ses.event = (u16)began;
    for (; p < end && p[0] != SES_END && !xf_bad; p = next) {
        ses.event++;
        gt_checks++;
        c = p[1] - 1;
        next = p + 2;
        if (strchr("gikoscruyvmafwnx", p[0]) != NULL && (c < 0 || c >= xf_n)) {
            ses_fail("no such client", c, p[0]);
            break;
        }
        if (ses.loud)
            printf("%u: %c %d\n", ses.event, p[0], c + 1);
        switch (p[0]) {
        case SES_WORD:
            ses_word(xf_c[c].d, p + 2);
            next = p + 4 + p[3];
            break;
        case SES_GRANT:
        case SES_LEFT:
        case SES_NUMBER:
            k = (u16)GUS_MIN(p[2], sizeof what - 1);
            memcpy(what, p + 3, k);
            what[k] = '\0';
            v = gus_get32(p + 3 + p[2]);
            next = p + 7 + p[2];
            if (p[0] == SES_GRANT) {
                rc = ses_grant(c, what, v, gus_get32(next));
                if (rc != GE_OK)
                    ses_fail("a grant", c, rc);
                next += 4;
            } else if ((p[0] == SES_LEFT ? ses_left(c, what)
                                         : ses_number(c, what)) != v) {
                ses_fail("something else is left of a grant", c, (long)v);
            }
            break;
        case SES_LIMIT:
            doc_srv_limit(xf_s, gus_get16(p + 1), gus_get16(p + 3));
            next = p + 5;
            break;
        case SES_OP:
            n = gus_get16(p + 3);
            op = p + 5;
            rc = ses_apply(xf_c[c].d, op, n, p[2]);
            if (rc != GE_OK)
                ses_fail("a change", c, rc);
            next = op + n;
            break;
        case SES_CANCEL:
            rc = doc_cancel(xf_c[c].d);
            if (rc != GE_OK)
                ses_fail("taking a step back", c, rc);
            break;
        case SES_SEND:
            k = doc_link(xf_c[c].d)->flying;
            doc_link_send(xf_c[c].d);
            if (k || !doc_link(xf_c[c].d)->flying)
                ses_fail("nothing was sent", c, 0);
            break;
        case SES_SERVE:
            ses_serve(c, p[2]);
            next = p + 3;
            break;
        case SES_TAKE:
            ses_take(c, p[2]);
            next = p + 3;
            break;
        case SES_UNDO:
        case SES_REDO:
            ses_undo(c, p[0] == SES_REDO);
            break;
        case SES_LOST:
            ses_lose(c);
            break;
        case SES_BACK:
            xf_mend(c);
            break;
        case SES_ANEW:
            ses_anew(c);
            break;
        case SES_SAVE:
            ses_save(c, p[2]);
            next = p + 3;
            break;
        case SES_QUIET:
            ses_quiet();
            next = p + 1;
            break;
        case SES_SUM:
            v = ses_same();
#ifdef GUS_HOST
            if (ses.loud)
                ses_print(xf_d);
#endif
            if (ses.writing)
                printf("%u = %08lx\n", ses.event, (unsigned long)v);
            if (v != gus_get32(p + 1) &&
                !(ses.writing && gus_get32(p + 1) == 0))
                ses_fail("another checksum than the recorded one", -1, 0);
            next = p + 5;
            break;
        case SES_NOTES:
        case SES_BACKS:
            k = xf_c[c].told[p[0] == SES_NOTES ? DOC_L_NOTE : DOC_L_BACK];
            if (ses.writing)
                printf("%u = %u\n", ses.event, k);
            else if (k != gus_get16(p + 2))
                ses_fail("told another number of times", c, k);
            next = p + 4;
            break;
        case SES_AGAIN:
            ses_close();
            k = ses.event;
            ses_open(name, type, clients);
            ses.event = k;
            next = p + 1;
            break;
        default:
            ses_fail("no such event", c, p[0]);
            break;
        }
        n = 0;
        if (next < end && next[0] == SES_SAID) {
            n = next[1];
            op = next + 2;
            next += 2 + n;
        } else {
            op = ses.said;
        }
        if (ses.writing) {
            if (ses.nsaid > 0) {
                printf("%u >", ses.event);
                for (k = 0; k < ses.nsaid; k++)
                    printf(" %u", ses.said[k]);
                printf("\n");
            }
        } else if (!xf_bad && (n != ses.nsaid ||
                               memcmp(op, ses.said, n) != 0)) {
            ses_fail("something else came of it", c, ses.nsaid);
            printf("recorded:");
            for (k = 0; k < n; k++)
                printf(" %u", op[k]);
            printf("\nnow:");
            for (k = 0; k < ses.nsaid; k++)
                printf(" %u", ses.said[k]);
            printf("\n");
        }
        ses.nsaid = 0;
    }
    rc = !xf_bad;
    ses_close();
    return rc && !xf_bad;
}

/* Not every test uses all of it. */
void ses_unused(void);
void ses_unused(void)
{
    (void)ses_play;
    (void)tc_calc;
    (void)tc_new;
    (void)tc_close;
    (void)tc_type;
    (void)tc_src;
    (void)tc_val;
    (void)tc_sum;
    (void)tc_copy;
    (void)tc_rnd;
}

#endif
