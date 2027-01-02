/* t_lkframe.c -- the frames and messages of the wire protocol (src/link/lkframe.c,
 * lkmsg.c) against docs/phase3/server.md, 1. The bytes in example() were written
 * down from the tables there, by hand: if one is changed, the document changes,
 * too. */
#include "gus.h"
#include "guscore.h"
#include "gusmem.h"
#include "guslink.h"
#ifdef GUS_HOST
#include "ca_int.h"
#include "gustext.h"
#include "gusedit.h"
#include "t_xf.h"
#include <stdlib.h>
#define RANDOM 100000L
#define EVERY 1                 /* cut and damage: each place, each value */
#else
#include "gtest.h"
#define RANDOM 1500L
#define EVERY 37
#endif

#define C LK_CLIENT
#define S LK_SERVER

static u8 out[LK_MSG_MAX + 512], again[LK_MSG_MAX], frame[LK_FRAME_MAX];
static u8 pool[27000];          /* for lists, items and texts */
static u16 npool;
static LkMsg m;
static int side;

static u32 seed = 1;

static u16 rnd(u16 n)
{
    seed = (seed * 1103515245UL + 12345) & 0xFFFFFFFFUL;
    return (u16)((seed >> 16) % n);
}

/* ================= an example of each kind ================= */

/* How large the fields are. */
#define SMALL 0
#define USUAL 1                 /* as in the table of bytes */
#define LARGE 2
static int lev;

static u32 N(u32 usual)
{
    return lev == SMALL ? 0 : lev == USUAL ? usual : 0xFFFFFFFFUL;
}

static u8 B(u8 usual)
{
    return (u8)(lev == SMALL ? 0 : lev == USUAL ? usual : 255);
}

/* A text of least to most bytes. */
static LkStr T(const char *usual, u16 least, u16 most)
{
    LkStr s;

    if (lev == USUAL) {
        s.p = (const u8 *)usual;
        s.n = (u16)strlen(usual);
        return s;
    }
    s.n = lev == SMALL ? least : most;
    s.p = pool + npool;
    CHECK(s.n <= sizeof pool - npool);
    memset(pool + npool, 'x', s.n);
    npool = (u16)(npool + s.n);
    return s;
}

/* Some bytes from `first` on. */
static void some(u8 *p, u8 first, int n)
{
    while (n-- > 0)
        *p++ = lev == USUAL ? first++ : B(0);
}

/* Records for a list: count of n bytes each. */
static void L(LkList *l, u16 count, u16 n, u8 a, u8 b)
{
    l->h = 0;
    l->p = pool + npool;
    l->n = count;
    l->len = (u16)(count * (n + 3));
    CHECK(l->len <= sizeof pool - npool);
    while (count-- > 0) {
        gus_put16(pool + npool, n);
        pool[npool + 2] = 0;
        memset(pool + npool + 3, 'y', n);
        pool[npool + 3] = a;
        pool[npool + 4] = b;
        npool = (u16)(npool + n + 3);
    }
}

/* These as they are on the line. */
static void raw_list(LkList *l, const u8 *p, u16 len, u16 n)
{
    l->h = 0;
    l->p = p;
    l->len = len;
    l->n = n;
}

static const u8 letter[] = { 0, 7, 0, 1, 0xE8, 7, 2, 0, 1, 'a' };
static const u8 two_ops[] = { 0, 1, 0, 'A', 0, 2, 1, 'B', 'C' };
static const u8 a_name[] = { 0, 5, 0, 5, 'b', 'o', 'l', 'd' };
static const u8 a_note[] = { 0, 6, 0, 1, 2, 'B', '7', '1', '2' };

static void entries(void)
{
    LkEntry e;
    u16 n = 0, i, most = lev == SMALL ? 0 : lev == USUAL ? 2 : 70;
    u8 *p = pool + 2000;

    for (i = 0; i < most; i++) {
        npool = 0;
        memset(&e, 0, sizeof e);
        e.no = i == 0 ? N(70012UL) : N(5);
        e.flags = (u8)(i == 0 ? LK_E_OPEN : LK_E_FOLDER);
        e.role = (u8)(i == 0 ? 4 : 2);
        e.type = T(i == 0 ? "write" : "", 0, 100);
        e.name = T(i == 0 ? "The Mill" : "Team", 1, 63);
        e.kb = i == 0 ? N(118) : N(0);
        e.time = i == 0 ? N(1767312000UL) : N(0);
        e.who = T(i == 0 ? "ann" : "", 0, 16);
        CHECK_EQ(lk_entry_put(&e, p, (u16)(sizeof pool - 2000), &n), GE_OK);
    }
    m.u.items.p = p;
    m.u.items.n = n;
}

static void names(int kind)
{
    LkName e;
    u16 n = 0, i, most = lev == SMALL ? 0 : lev == USUAL ? 2 : 80;
    u8 *p = pool + 2000;

    for (i = 0; i < most; i++) {
        npool = 0;
        memset(&e, 0, sizeof e);
        e.flags = (u8)(i == 0 ? 0 : kind == LK_ROLES ? LK_R_GROUP | LK_R_ABOVE
                                                     : LK_R_GROUP);
        e.role = (u8)(i == 0 ? 4 : 2);
        e.name = T(i == 0 ? "ann" : "sales", 1, 16);
        e.full = T(i == 0 ? "Ann Miller" : "", 0, 200);
        CHECK_EQ(lk_name_put(&e, kind, p, (u16)(sizeof pool - 2000), &n),
                 GE_OK);
    }
    m.u.items.p = p;
    m.u.items.n = n;
}

static void numbers(void)
{
    u16 n = 0, i;

    m.u.presence.count = lev == SMALL ? 0 : lev == USUAL ? 2 : 200;
    for (i = 0; i < (u16)m.u.presence.count; i++)
        CHECK_EQ(lk_num_put(i == 0 ? N(1000) : N(5), pool, sizeof pool, &n),
                 GE_OK);
    m.u.presence.at.p = pool;
    m.u.presence.at.n = n;
}

static void open_it(u8 flags)
{
    m.u.open.doc = N(70012UL);
    m.u.open.replica = N(0x9F3A22C1UL);
    m.u.open.epoch = N(3);
    m.u.open.rev = N(1000);
    m.u.open.seq = N(1211);
    m.u.open.flags = flags;
    m.u.open.window = N(4096);
    if (flags & LK_OPEN_PART) {
        m.u.open.copy_rev = N(41800UL);
        m.u.open.copy_crc = N(0x01020304UL);
        m.u.open.offset = N(30000);
    }
}

static void opened_it(u8 then)
{
    m.u.opened.role = (u8)(lev == SMALL ? 1 : lev == USUAL ? 3 : 4);
    m.u.opened.slot = (u8)(lev == LARGE ? 31 : B(2));
    m.u.opened.mark = 'P';
    m.u.opened.replica = N(0x9F3A22C1UL);
    m.u.opened.epoch = N(3);
    m.u.opened.rev = N(41800UL);
    m.u.opened.seq = N(1211);
    m.u.opened.then = then;
    if (then == LK_THEN_COPY) {
        m.u.opened.size = N(120832UL);
        m.u.opened.copy_rev = N(41800UL);
        m.u.opened.copy_crc = N(0x01020304UL);
        m.u.opened.offset = N(0);
    }
}

static void doc_it(u32 rev, u32 seq)
{
    m.u.doc.rev = N(rev);
    m.u.doc.seq = N(seq);
}

static void ops_it(void)
{
    if (lev == USUAL) {
        raw_list(&m.u.doc.ops, letter, sizeof letter, 1);
    } else if (lev == LARGE) {          /* as 1.2 derives it */
        L(&m.u.doc.ops, 64, 256, 1, 2);
        L(&m.u.doc.names, 64, 33, 1, 'n');
        if (m.kind == LK_REMOTE)
            L(&m.u.doc.notes, 32, 222, 1, 100);
    }
}

#define NUMBER "A1A2A3A4A5A6A7A8"
#define SALT "B1B2B3B4B5B6B7B8"
#define SIXTEEN "D0D1D2D3D4D5D6D7D8D9DADBDCDDDEDF"
#define LETTER "0A 0007 00 01E80702000161"

/* Makes example i in m, and side; what its frame is in the size USUAL. NULL: there
 * are no more. */
static const char *example(int i)
{
#define K(k, ch, from) (m.kind = (k), m.channel = (ch), side = (from))
    memset(&m, 0, sizeof m);
    npool = 0;
    m.q = 7;
    switch (i) {
    case 0:
        K(LK_HELLO, 0, C);
        m.u.hello.major = m.u.hello.oldest = 1;
        m.u.hello.frame = lev == SMALL ? 256 : N(1024);
        m.u.hello.message = lev == SMALL ? 256 : N(28672);
        m.u.hello.formula = N(7);
        m.u.hello.edition = B(1);
        m.u.hello.speed = N(96);
        m.u.hello.protections = T("\020", 0, 254);
        m.u.hello.protections.n++;      /* and the 0 behind it */
        if (lev != USUAL)
            pool[npool++] = 0;
        m.u.hello.exchanges.p = (const u8 *)"";
        m.u.hello.exchanges.n = 1;
        m.u.hello.logins = T("\001", 0, 255);
        m.u.hello.program = T("0.3.0", 0, 300);
        m.u.hello.machine = T("PC-PIET", 0, 300);
        return "01 00 23 475553 0100 01 8008 80E001 07 01 60 021000 0100 0101"
               "05'0.3.0' 07'PC-PIET'";
    case 1:
        K(LK_HELLO, 0, S);
        m.u.hello_s.major = 1;
        m.u.hello_s.frame = lev == SMALL ? 256 : N(1024);
        m.u.hello_s.message = lev == SMALL ? 256 : N(28672);
        m.u.hello_s.formula = N(7);
        m.u.hello_s.login = B(1);
        m.u.hello_s.ping = B(30);
        m.u.hello_s.pace = N(100);
        some(m.u.hello_s.store, 1, 8);
        m.u.hello_s.time = N(1767312000UL);
        m.u.hello_s.name = T("mill", 0, 300);
        return "01 00 22 475553 0100 8008 80E001 07 00 00 01 1E 64"
               "0102030405060708 8095DCCA06 04'mill'";
    case 2:
        K(LK_AUTH, 0, C);
        m.u.auth.step = 1;
        m.u.auth.name = T("piet", 1, 16);
        some(m.u.auth.number, 0xA1, 8);
        return "02 00 0E 01 04'piet'" NUMBER;
    case 3:
        K(LK_AUTH, 0, S);
        m.u.auth.step = 2;
        some(m.u.auth.salt, 0xB1, 8);
        m.u.auth.rounds = lev == LARGE ? LK_ROUNDS_MAX : N(16);
        some(m.u.auth.number, 0xA1, 8);
        return "02 00 12 02" SALT "10" NUMBER;
    case 4:
        K(LK_AUTH, 0, C);
        m.u.auth.step = 3;
        some(m.u.auth.proof, 0xD0, 16);
        return "02 00 11 03" SIXTEEN;
    case 5:
        K(LK_AUTH, 0, S);
        m.u.auth.step = 4;
        some(m.u.auth.proof, 0xD0, 16);
        m.u.auth.flags = B(LK_AUTH_CHANGE);
        return "02 00 12 04" SIXTEEN "01";
    case 6:
        K(LK_SECURE, 0, C);
        m.u.secure.step = B(1);
        m.u.secure.data = T("key", 0, 500);
        return "03 00 04 01'key'";
    case 7:
        K(LK_PING, 0, C);
        m.u.ping = B(42);
        return "04 00 01 2A";
    case 8:
        K(LK_PONG, 0, S);
        m.u.ping = B(42);
        return "05 00 01 2A";
    case 9:
        K(LK_BYE, 0, S);
        m.u.end.code = (u8)(lev == USUAL ? LK_CODE(GE_CANCEL) : B(0));
        m.u.end.text = T("The server was stopped", 0, 5000);
        return "06 00 18 0C 16'The server was stopped'";
    case 10:
        K(LK_ERROR, 0, S);
        m.u.end.code = (u8)(lev == USUAL ? LK_CODE(GE_EXISTS) : B(0));
        m.u.end.text = T("There", 0, 5000);
        return "07 00 08 07 04 05'There'";
    case 11:
        K(LK_DONE, 0, S);
        m.u.number = N(70012UL);
        return "08 00 04 07 FCA204";
    case 12:
        K(LK_WINDOW, 3, C);
        m.u.number = N(1024);
        return "09 03 02 8008";
    case 13:
        K(LK_LIST, 0, C);
        m.u.list.folder = N(1);
        m.u.list.first = N(300);
        return "10 00 04 07 01 AC02";
    case 14:
        K(LK_ENTRY, 0, S);
        entries();
        return "11 00 2B 07"
               "FCA204 02 04 05'write' 08'The Mill' 76 8095DCCA06 03'ann'"
               "05 01 02 00 04'Team' 00 00 00";
    case 15:
        K(LK_MAKE, 0, C);
        m.u.make.folder = N(5);
        m.u.make.flags = B(0);
        m.u.make.type = T("calc", 0, 300);
        m.u.make.name = T("Budget 2027", 1, 63);
        return "12 00 14 07 05 00 04'calc' 0B'Budget 2027'";
    case 16:
        K(LK_MOVE, 0, C);
        m.u.move.entry = N(70012UL);
        m.u.move.folder = N(5);
        m.u.move.name = T("Old Mill", 1, 63);
        return "13 00 0E 07 FCA204 05 08'Old Mill'";
    case 17:
        K(LK_TRASH, 0, C);
        m.u.trash.entry = N(70012UL);
        m.u.trash.what = (u8)(lev == LARGE ? 3 : 1);
        return "14 00 05 07 FCA204 01";
    case 18:
        K(LK_ROLES_ASK, 0, C);
        m.u.roles.entry = N(70012UL);
        return "15 00 04 07 FCA204";
    case 19:
        K(LK_ROLES, 0, S);
        names(LK_ROLES);
        return "16 00 0F 07 00 04 03'ann' 03 02 05'sales'";
    case 20:
        K(LK_ROLES_SET, 0, C);
        m.u.roles.entry = N(70012UL);
        m.u.roles.flags = B(LK_R_GROUP);
        m.u.roles.role = (u8)(lev == LARGE ? 4 : B(3));
        m.u.roles.name = T("sales", 1, 16);
        return "17 00 0C 07 FCA204 01 03 05'sales'";
    case 21:
        K(LK_NAMES_ASK, 0, C);
        return "18 00 01 07";
    case 22:
        K(LK_NAMES, 0, S);
        names(LK_NAMES);
        return "19 00 19 07 00 03'ann' 0A'Ann Miller' 01 05'sales' 00";
    case 23:
        K(LK_PASSWORD, 0, C);
        some(m.u.password.salt, 0xB1, 8);
        m.u.password.rounds = lev == LARGE ? LK_ROUNDS_MAX : N(16);
        some(m.u.password.stored, 0xD0, 16);
        some(m.u.password.server, 0xE0, 16);
        some(m.u.password.check, 0xF0, 16);
        return "1A 00 3A 07" SALT "10" SIXTEEN
               "E0E1E2E3E4E5E6E7E8E9EAEBECEDEEEF"
               "F0F1F2F3F4F5F6F7F8F9FAFBFCFDFEFF";
    case 24:
        K(LK_OPEN, 3, C);
        open_it(0);
        return "20 03 0F FCA204 9F3A22C1 03 E807 BB09 00 8020";
    case 25:
        K(LK_OPEN, 3, C);
        open_it(LK_OPEN_NEW | LK_OPEN_PART);
        return "20 03 19 FCA204 9F3A22C1 03 E807 BB09 03 8020"
               "C8C602 01020304 B0EA01";
    case 26:
        K(LK_OPENED, 3, S);
        opened_it(LK_THEN_CATCHUP);
        return "21 03 0F 00 03 02'P' 9F3A22C1 03 C8C602 BB09 00";
    case 27:
        K(LK_OPENED, 3, S);
        opened_it(LK_THEN_COPY);
        return "21 03 1A 00 03 02'P' 9F3A22C1 03 C8C602 BB09 01"
               "80B007 C8C602 01020304 00";
    case 28:
        K(LK_OPENED, 3, S);
        m.u.opened.status = LK_CODE(GE_PERM);
        return "21 03 0C 0A 00 00 00 00000000 00 00 00 00";
    case 29:
        K(LK_CLOSE, 3, C);
        return "22 03 00";
    case 30:
        K(LK_CLOSE, 3, S);
        m.u.end.code = (u8)(lev == USUAL ? LK_CODE(GE_PERM) : B(0));
        return "22 03 01 0A";
    case 31:
        K(LK_SNAP, 3, S);
        m.u.bytes = T("%gus", 0, 4096);
        return "23 03 04'%gus'";
    case 32:
        K(LK_SNAP_END, 3, S);
        m.u.whole.rev = N(41800UL);
        m.u.whole.size = N(120832UL);
        m.u.whole.crc = N(0xDEADBEEFUL);
        return "24 03 0A C8C602 80B007 DEADBEEF";
    case 33:
        K(LK_PUT, 3, C);
        m.u.bytes = T("%gus", 0, 4096);
        return "25 03 04'%gus'";
    case 34:
        K(LK_PUT_END, 3, C);
        m.u.whole.size = N(120832UL);
        m.u.whole.crc = N(0xDEADBEEFUL);
        return "26 03 07 80B007 DEADBEEF";
    case 35:
        K(LK_PROGRESS, 3, S);
        m.u.progress.done = N(42);
        m.u.progress.of = N(118);
        return "27 03 02 2A 76";
    case 36:
        K(LK_OP, 3, C);
        doc_it(1000, 1211);
        ops_it();
        return "30 03 10 E807 BB09" LETTER "00";
    case 37:
        K(LK_OP, 3, C);
        doc_it(1000, 1211);
        raw_list(&m.u.doc.ops, two_ops, sizeof two_ops, 2);
        raw_list(&m.u.doc.names, a_name, sizeof a_name, 1);
        return "30 03 17 E807 BB09 09 0001 00'A' 0002 01'BC' 08 0005 00 05'bold'";
    case 38:
        K(LK_CATCHUP, 3, C);
        doc_it(41800UL, 1211);
        m.u.doc.form = (u8)(lev == LARGE ? 2 : B(1));
        m.u.doc.most = N(256);
        return "31 03 08 C8C602 BB09 01 8002";
    case 39:
        K(LK_ACK, 3, S);
        doc_it(1001, 1211);
        return "32 03 04 BB09 E907";
    case 40:
        K(LK_REMOTE, 3, S);
        doc_it(1001, 0);
        m.u.doc.slot = (u8)(lev == LARGE ? 31 : B(2));
        ops_it();
        return "33 03 11 E907 02 00" LETTER "00 00";
    case 41:
        K(LK_REMOTE, 3, S);
        doc_it(1001, 0);
        m.u.doc.slot = 1;
        raw_list(&m.u.doc.notes, a_note, sizeof a_note, 1);
        m.u.doc.has_first = 1;
        m.u.doc.first = N(1000);
        return "33 03 12 E907 01 00 00 00 09 0006 00 01 02'B712' E807";
    case 42:
        K(LK_NAK, 3, S);
        doc_it(1001, 1211);
        m.u.doc.why = LK_CODE(GE_PERM);
        m.u.doc.slot = LK_NOBODY;
        return "34 03 06 BB09 E907 0A FF";
    case 43:
        K(LK_NAK, 3, S);
        doc_it(1001, 1211);
        m.u.doc.why = LK_WHY_REFUSE;
        m.u.doc.slot = 2;
        return "34 03 06 BB09 E907 FF 02";
    case 44:
        K(LK_STALE, 3, S);
        doc_it(1001, 0);
        m.u.doc.why = LK_CODE(GE_NOTFOUND);
        return "35 03 04 E907 00 03";
    case 45:
        K(LK_JOINED, 3, S);
        doc_it(1001, 1211);
        return "36 03 04 E907 BB09";
    case 46:
        K(LK_CHECK, 3, S);
        doc_it(1001, 0);
        m.u.doc.sum = N(0xDEADBEEFUL);
        return "37 03 06 E907 DEADBEEF";
    case 47:
        K(LK_GRANT_ASK, 3, C);
        m.u.grant.kind = T("cmt", 0, 200);
        m.u.grant.count = N(32);
        return "38 03 05 03'cmt' 20";
    case 48:
        K(LK_GRANT, 3, S);
        m.u.grant.kind = T("cmt", 0, 200);
        m.u.grant.first = N(412);
        m.u.grant.count = N(32);
        return "39 03 07 03'cmt' 9C03 20";
    case 49:
        K(LK_PRESENCE, 3, C);
        m.u.presence.state = B(LK_PRES_BACK);
        numbers();
        return "3A 03 05 01 02 E807 05";
    case 50:
        K(LK_PRESENCE, 3, S);
        m.u.presence.slot = (u8)(lev == LARGE ? 31 : B(2));
        m.u.presence.state = B(LK_PRES_BACK);
        numbers();
        return "3A 03 06 02 01 02 E807 05";
    case 51:
        K(LK_WHO, 3, S);
        m.u.who.here = 1;
        m.u.who.slot = (u8)(lev == LARGE ? 31 : B(2));
        m.u.who.mark = 'P';
        m.u.who.role = (u8)(lev == SMALL ? 1 : lev == USUAL ? 3 : 4);
        m.u.who.name = T("piet", 1, 16);
        m.u.who.full = T("Piet Hein", 0, 300);
        return "3B 03 13 01 02'P' 03 04'piet' 09'Piet Hein'";
    case 52:
        K(LK_WHO, 3, S);
        m.u.who.slot = (u8)(lev == LARGE ? 31 : B(2));
        return "3B 03 02 00 02";
    case 53:
        K(LK_VERSION, 3, C);
        m.u.version.label = T("Final", 0, 300);
        return "3C 03 06 05'Final'";
    case 54:
        K(LK_VERSION, 3, S);
        m.u.version.rev = N(1001);
        m.u.version.slot = (u8)(lev == LARGE ? 31 : B(2));
        m.u.version.time = N(1767312000UL);
        m.u.version.label = T("Final", 0, 300);
        return "3C 03 0E E907 02 8095DCCA06 05'Final'";
    case 55:
        K(LK_ROLE, 3, S);
        m.u.role = (u8)(lev == LARGE ? 4 : 1);
        return "3D 03 01 01";
    case 56:
        K(LK_ADMIN, 0, C);
        m.u.admin.what = B(LK_ADMIN_STATUS);
        m.u.admin.arg = T("all", 0, 300);
        return "1B 00 06 07 01 03'all'";
    case 57:
        K(LK_TEXT, 0, S);
        m.u.text = T("Links (5 of 16)", 0, 5000);
        return "1C 00 11 07 0F'Links (5 of 16)'";
    case 58:
        K(LK_AUTH, 0, C);
        m.u.auth.step = 5;
        return "02 00 01 05";
    case 59:
        K(LK_AUTH, 0, S);
        m.u.auth.step = 6;
        m.u.auth.name = T("piet", 1, 16);
        m.u.auth.flags = B(LK_AUTH_ADMIN);
        return "02 00 07 06 04'piet' 02";
    }
    return NULL;
#undef K
}

/* ================= reading ================= */

static LkReader rd;

static void listen_to(u16 size)
{
    lk_reader_init(&rd, frame, sizeof frame);
    lk_reader_open(&rd, 3, 1);
    CHECK_EQ(lk_reader_limits(&rd, size, LK_MSG_MAX), GE_OK);
}

/* Takes a message apart and puts it together again: what was understood has to
 * be what was there. On the host it lies in memory of just its size. */
static int understood(const LkRaw *r, int from)
{
    static LkMsg got;
    LkRaw x = *r;
    u16 n, n2;
    int rc;
#ifdef GUS_HOST
    u8 *own = (u8 *)malloc(r->n > 0 ? r->n : 1);

    memcpy(own, r->p, r->n);
    x.p = own;
    if (r->n == 0) {            /* not even one byte */
        free(own);
        own = (u8 *)malloc(1);
        x.p = own + 1;
    }
#endif
    rc = lk_msg_get(&got, &x, from);
    if (rc == GE_OK) {
        CHECK_EQ(lk_msg_size(&got, from, &n2), GE_OK);
        CHECK_EQ(lk_msg_put(&got, from, again, sizeof again, &n), GE_OK);
        CHECK_EQ(n, n2);
        CHECK(n <= x.n && memcmp(again, x.p, n) == 0);
    } else {
        CHECK(rc == GE_FORMAT || rc == GE_UNSUPPORTED || rc == GE_VERSION);
    }
#ifdef GUS_HOST
    free(own);
#endif
    return rc;
}

static u16 unhex(const char *s, u8 *to)
{
    static const char digits[] = "0123456789ABCDEF";
    u16 n = 0;

    while (*s != '\0') {
        if (*s == ' ') {
            s++;
        } else if (*s == '\'') {
            while (*++s != '\'')
                to[n++] = (u8)*s;
            s++;
        } else {
            to[n++] = (u8)((strchr(digits, s[0]) - digits) << 4 |
                           (strchr(digits, s[1]) - digits));
            s += 2;
        }
    }
    return n;
}

/* ================= tests ================= */

/* The layout of every kind. */
static void t_bytes(void)
{
    static u8 want[300];
    const char *hex;
    u16 n, len, used;
    LkRaw r;
    int i;

    lev = USUAL;
    for (i = 0; (hex = example(i)) != NULL; i++) {
        n = unhex(hex, want);
        CHECK_EQ(lk_msg_frames(&m, side, 256, out, sizeof out, &len), GE_OK);
        if (len != n || memcmp(out, want, n) != 0) {
            GT_FAIL_AT();
            printf("example %d, kind %d: other bytes than %s\n", i, m.kind,
                   hex);
        }
        listen_to(256);
        CHECK_EQ(lk_read(&rd, want, n, &used, &r), 1);
        CHECK_EQ(used, n);
        CHECK(r.kind == m.kind && r.channel == m.channel);
        CHECK_EQ(understood(&r, side), GE_OK);
        lk_reader_close(&rd);
    }
    CHECK_EQ(i, 60);
}

/* Every kind in three sizes and for two sizes of frames. */
static void t_round(void)
{
    static const u16 sizes[2] = { 256, LK_FRAME_MAX };
    u16 len, used, at, size, big = 0;
    LkRaw r;
    int i, k, rc;

    for (lev = SMALL; lev <= LARGE; lev++)
        for (i = 0; example(i) != NULL; i++)
            for (k = 0; k < 2; k++) {
                CHECK_EQ(lk_msg_size(&m, side, &size), GE_OK);
                big = GUS_MAX(big, size);
                CHECK_EQ(lk_msg_frames(&m, side, sizes[k], out, sizeof out,
                                       &len), GE_OK);
                /* There is not a byte too much asked for. */
                CHECK_EQ(lk_msg_frames(&m, side, sizes[k], out, len, &used),
                         GE_OK);
                CHECK_EQ(lk_msg_frames(&m, side, sizes[k], out,
                                       (u16)(len - 1), &used), GE_TOOBIG);
                CHECK_EQ(lk_msg_frames(&m, side, sizes[k], out, len, &used),
                         GE_OK);
                listen_to(sizes[k]);
                rc = lk_read(&rd, out, len, &at, &r);
                CHECK_EQ(rc, 1);
                CHECK_EQ(at, len);
                CHECK_EQ(mem_locks(), size > sizes[k]);
                if (rc == 1) {
                    CHECK_EQ(r.n, size);
                    CHECK_EQ(understood(&r, side), GE_OK);
                    /* Into buffers of its own it is the same. */
                    CHECK_EQ(lk_msg_put(&m, side, again, sizeof again, &used),
                             GE_OK);
                    CHECK(used == r.n && memcmp(again, r.p, used) == 0);
                }
                lk_reader_close(&rd);
                CHECK_EQ(mem_used(), 0);
            }
    /* The REMOTE that the largest message is derived from in 1.2. */
    CHECK_EQ(big, 16576 + 64 * 36 + 32 * 225 + 5 + 1 + 5 + 3 + 2 + 2);
}

/* What was read, field by field where a mistake could hide: in the others the
 * bytes say it. */
static void t_fields(void)
{
    LkMsg g;
    LkRaw r;
    LkEntry e;
    LkName w;
    LkStr left;
    u32 v;
    u16 n;

    lev = USUAL;
#define BACK(i) (void)example(i); \
    CHECK_EQ(lk_msg_put(&m, side, out, sizeof out, &n), GE_OK); \
    r.kind = m.kind; r.channel = m.channel; r.p = out; r.n = n; \
    CHECK_EQ(lk_msg_get(&g, &r, side), GE_OK)
    BACK(0);
    CHECK(g.u.hello.frame == 1024 && g.u.hello.message == LK_MSG_MAX);
    CHECK(g.u.hello.speed == 96 && g.u.hello.machine.n == 7);
    CHECK_MEM(g.u.hello.machine.p, "PC-PIET", 7);
    BACK(14);
    left = g.u.items;
    CHECK_EQ(g.q, 7);
    CHECK_EQ(lk_entry_get(&left, &e), 1);
    CHECK(e.no == 70012UL && e.kb == 118 && e.time == 1767312000UL);
    CHECK_EQ(lk_entry_get(&left, &e), 1);
    CHECK(e.flags == LK_E_FOLDER && e.name.n == 4 && e.who.n == 0);
    CHECK_EQ(lk_entry_get(&left, &e), 0);
    BACK(22);
    left = g.u.items;
    CHECK_EQ(lk_name_get(&left, LK_NAMES, &w), 1);
    CHECK(w.full.n == 10 && w.name.n == 3);
    BACK(37);
    CHECK(g.u.doc.ops.n == 2 && g.u.doc.names.n == 1 && g.u.doc.notes.n == 0);
    BACK(40);
    CHECK(!g.u.doc.has_first && g.u.doc.ops.n == 1 && g.u.doc.slot == 2);
    /* Its author has lost his slot; and a slot that there cannot be. */
    m.u.doc.slot = LK_NOBODY;
    CHECK_EQ(lk_msg_put(&m, side, out, sizeof out, &n), GE_OK);
    r.n = n;
    CHECK_EQ(lk_msg_get(&g, &r, side), GE_OK);
    CHECK_EQ(g.u.doc.slot, LK_NOBODY);
    m.u.doc.slot = DOC_SRV_CLIENTS;
    CHECK(lk_msg_put(&m, side, out, sizeof out, &n) != GE_OK);
    BACK(41);
    CHECK(g.u.doc.has_first && g.u.doc.first == 1000);
    BACK(50);
    left = g.u.presence.at;
    CHECK_EQ(g.u.presence.count, 2);
    CHECK_EQ(lk_num_get(&left, &v), 1);
    CHECK_EQ(v, 1000);
    CHECK_EQ(lk_num_get(&left, &v), 1);
    CHECK_EQ(v, 5);
    CHECK_EQ(lk_num_get(&left, &v), 0);
#undef BACK
}

/* ---- a stream of them ---- */

/* All examples one after the other, and a long message with others between its
 * parts; returns the length. */
static u16 stream(void)
{
    u16 at = 0, n, i, big;
    LkStr s;

    lev = USUAL;
    for (i = 0; example(i) != NULL; i++) {
        CHECK_EQ(lk_msg_frames(&m, side, 256, out + at,
                               (u16)(sizeof out - at), &n), GE_OK);
        at = (u16)(at + n);
    }
    for (i = 0; i < 3; i++) {
        out[at++] = (u8)(LK_OP | (i < 2 ? LK_MORE : 0));
        out[at++] = 3;
        out[at++] = 100;
        memset(out + at, 'a' + i, 100);
        at = (u16)(at + 100);
        memcpy(out + at, "\004\000\001\007", 4);        /* PING */
        at = (u16)(at + 4);
    }
    lev = LARGE;
    (void)example(53);
    s = m.u.version.label;
    CHECK_EQ(lk_msg_frames(&m, side, 256, out + at, (u16)(sizeof out - at),
                           &big), GE_OK);
    CHECK(s.n == 300 && big > 300);
    return (u16)(at + big);
}

/* A checksum over the messages in n bytes of out that come in pieces of the sizes
 * that piece() gives. */
static int pieces;              /* > 0: of so many bytes; else one cut at -pieces */
static u16 piece(u16 at, u16 n)
{
    u16 k = pieces > 0 ? (u16)pieces
                       : at < (u16)-pieces ? (u16)(-pieces - at) : n;

    return GUS_MIN(k, (u16)(n - at));
}

static u32 read_all(u16 n, int *count)
{
    u32 crc = 0;
    u16 at = 0, k, used;
    LkRaw r;
    int rc;

    listen_to(256);
    *count = 0;
    while (at < n) {
        k = piece(at, n);
        do {
            rc = lk_read(&rd, out + at, k, &used, &r);
            at = (u16)(at + used);
            k = (u16)(k - used);
            if (rc == 1) {
                crc = gus_crc32(crc, &r.kind, 1);
                crc = gus_crc32(crc, r.p, r.n);
                ++*count;
            }
        } while (rc == 1);
        CHECK_EQ(rc, GE_OK);
        if (rc != GE_OK)
            break;
    }
    lk_reader_close(&rd);
    return crc;
}

static void t_splits(void)
{
    const u16 n = stream();
    u32 whole;
    int count, c, k;

    pieces = (int)n;
    whole = read_all(n, &count);
    CHECK_EQ(count, 60 + 4 + 1);
    for (pieces = 1; pieces < 40; pieces += EVERY) {
        CHECK_EQ(read_all(n, &c), whole);
        CHECK_EQ(c, count);
    }
    for (k = 1; k < (int)n; k += EVERY) {
        pieces = -k;
        CHECK_EQ(read_all(n, &c), whole);
        CHECK_EQ(c, count);
    }
    CHECK_EQ(mem_used(), 0);
}

/* ---- what is wrong ---- */

/* The n bytes at p: 1, 0 or an error, as lk_read(). */
static int say(const char *p, u16 n)
{
    LkRaw r;
    u16 used;

    return lk_read(&rd, (const u8 *)p, n, &used, &r);
}

static void t_frames(void)
{
    LkRaw r;
    u16 used, i;
    int rc;

#define WRONG(s) listen_to(256); CHECK_EQ(say(s, sizeof s - 1), GE_FORMAT); \
    CHECK_EQ(say("\004\000\001\007", 4), GE_FORMAT); lk_reader_close(&rd)
    WRONG("\000");                      /* no kind */
    WRONG("\200");
    WRONG("\060\004");                  /* not open */
    WRONG("\060\377");                  /* no channel */
    WRONG("\040\040");                  /* nor for OPEN */
    WRONG("\060\003\201\002");          /* 257 bytes */
    WRONG("\060\003\200\000");          /* 0 in two bytes */
    WRONG("\060\003\200\200");          /* three bytes */
    WRONG("\260\003\001a\261\003\000"); /* another kind */
#undef WRONG
    listen_to(256);
    CHECK_EQ(say("\040\005\000", 3), 1);        /* OPEN opens */
    lk_reader_open(&rd, 3, 0);
    CHECK_EQ(say("\060\003\000", 3), GE_FORMAT);
    lk_reader_close(&rd);
    /* Before HELLO. */
    lk_reader_init(&rd, frame, sizeof frame);
    CHECK_EQ(say("\004\003", 2), GE_FORMAT);
    lk_reader_close(&rd);
    lk_reader_init(&rd, frame, 255);
    CHECK_EQ(say("\004", 1), GE_RANGE);
    lk_reader_init(&rd, frame, sizeof frame);
    CHECK_EQ(lk_reader_limits(&rd, 255, LK_MSG_MAX), GE_RANGE);
    CHECK_EQ(lk_reader_limits(&rd, LK_FRAME_MAX + 1, LK_MSG_MAX), GE_RANGE);
    CHECK_EQ(lk_reader_limits(&rd, 1024, 1023), GE_RANGE);
    CHECK_EQ(lk_reader_limits(&rd, 1024, LK_MSG_MAX + 1UL), GE_RANGE);
    /* A second long message while there is one: 1.2. */
    listen_to(256);
    lk_reader_open(&rd, 4, 1);
    CHECK_EQ(say("\260\003\001a", 4), 0);
    CHECK_EQ(say("\060\004\001b", 4), 1);
    CHECK_EQ(say("\260\004\001b", 4), GE_FORMAT);
    CHECK_EQ(mem_used(), 0);
    /* Longer than a message may be. */
    lk_reader_init(&rd, frame, sizeof frame);
    CHECK_EQ(lk_reader_limits(&rd, 256, 1000), GE_OK);
    for (rc = 0, i = 0; rc == 0 && i < 10; i++) {
        memcpy(out, "\377\000\200\002", 4);
        rc = lk_read(&rd, out, 260, &used, &r);
    }
    CHECK_EQ(rc, GE_FORMAT);
    CHECK_EQ(i, 4);
    CHECK_EQ(mem_used(), 0);
    /* One with nothing in it, in two parts. */
    listen_to(256);
    CHECK_EQ(say("\377\000\000\177\000\000", 6), 1);
    lk_read_done(&rd);
    CHECK_EQ(mem_used(), 0);
    lk_reader_close(&rd);
}

/* Messages cross the CLOSE of the other side: a channel is open until both have
 * sent one (1.6). */
static void t_closing(void)
{
    int from;

    for (from = C; from <= S; from++) {
        /* This side has sent its CLOSE. What the other one had sent before it saw
         * that comes first, a long message among it, then its CLOSE. */
        const char *late = from == C ? "\060\003\005\001\001\000\000\000"
                                     : "\062\003\002\001\001";
        const u16 n = from == C ? 8 : 5;

        listen_to(256);
        CHECK_EQ(say(late, n), 1);
        CHECK_EQ(say(from == C ? "\260\003\001a" : "\263\003\001a", 4), 0);
        CHECK_EQ(say(from == C ? "\060\003\001b" : "\063\003\001b", 4), 1);
        CHECK_EQ(say(from == C ? "\042\003\000" : "\042\003\001\000",
                     (u16)(from == C ? 3 : 4)), 1);
        lk_reader_open(&rd, 3, 0);
        /* The number can be used again. The link is still good. */
        CHECK_EQ(say("\004\000\001\007", 4), 1);
        CHECK_EQ(say("\040\003\000", 3), 1);
        lk_reader_open(&rd, 3, 1);
        CHECK_EQ(say(late, n), 1);
        /* Behind both it ends the link. */
        lk_reader_open(&rd, 3, 0);
        CHECK_EQ(say(late, n), GE_FORMAT);
        lk_reader_close(&rd);
        CHECK_EQ(mem_used(), 0);
    }
}

static void t_nomem(void)
{
    static MemH hog[300];
    int i, n = 0;

    while (n < 300 && mem_largest() >= 200 &&
           (hog[n] = mem_alloc(GUS_MIN(mem_largest(), 30000))) != 0)
        n++;
    CHECK(mem_largest() < 200);
    listen_to(256);
    out[0] = LK_OP | LK_MORE;
    out[1] = 3;
    out[2] = 0x80;
    out[3] = 2;
    CHECK_EQ(say((const char *)out, 260), GE_NOMEM);
    CHECK_EQ(say("\004\000\001\007", 4), GE_NOMEM);
    lk_reader_close(&rd);
    for (i = 0; i < n; i++)
        mem_free(hog[i]);
    CHECK_EQ(mem_used(), 0);
}

/* A message of n bytes as it came to this kind. */
static int get(int kind, int ch, int from, const char *p, u16 n)
{
    LkRaw r;

    r.kind = (u8)kind;
    r.channel = (u8)ch;
    r.p = (const u8 *)p;
    r.n = n;
    return understood(&r, from);
}

/* Values that the design does not allow; most are refused on the way out, too. */
static void t_values(void)
{
    u16 n;

#define GET(k, ch, from, s) get(k, ch, from, s, sizeof s - 1)
    /* Kinds that are passed over. */
    CHECK_EQ(GET(LK_NOTIFY, 0, S, "\001"), GE_UNSUPPORTED);
    CHECK_EQ(GET(64, 3, C, "\001"), GE_UNSUPPORTED);
    CHECK_EQ(GET(LK_ACK, 3, C, "\001\001"), GE_UNSUPPORTED);
    CHECK_EQ(GET(LK_ACK, 0, S, "\001\001"), GE_UNSUPPORTED);
    CHECK_EQ(GET(LK_LIST, 3, C, "\001\001\000"), GE_UNSUPPORTED);
    /* A later minor version has more at the end. */
    CHECK_EQ(GET(LK_ACK, 3, S, "\001\001more"), GE_OK);
    /* Numbers: too long, more than 32 bits, cut off. */
    CHECK_EQ(GET(LK_WINDOW, 3, C, "\377\377\377\377\017"), GE_OK);
    CHECK_EQ(GET(LK_WINDOW, 3, C, "\377\377\377\377\037"), GE_FORMAT);
    CHECK_EQ(GET(LK_WINDOW, 3, C, "\377\377\377\377\377\001"), GE_FORMAT);
    CHECK_EQ(GET(LK_WINDOW, 3, C, "\201\000"), GE_FORMAT);
    CHECK_EQ(GET(LK_WINDOW, 3, C, "\201"), GE_FORMAT);
    /* No request 0. */
    CHECK_EQ(GET(LK_NAMES_ASK, 0, C, "\000"), GE_FORMAT);
    /* Rounds of stretching: 1,024 and one more. */
    CHECK_EQ(GET(LK_AUTH, 0, S, "\002" "12345678\200\010" "12345678"), GE_OK);
    CHECK_EQ(GET(LK_AUTH, 0, S, "\002" "12345678\201\010" "12345678"),
             GE_FORMAT);
    CHECK_EQ(GET(LK_PASSWORD, 0, C, "\001" "12345678\201\010"
                 "0123456789abcdef0123456789abcdef0123456789abcdef"), GE_FORMAT);
    /* One byte of the check is missing. */
    CHECK_EQ(GET(LK_PASSWORD, 0, C, "\001" "12345678\020"
                 "0123456789abcdef0123456789abcdef0123456789abcdef"), GE_OK);
    CHECK_EQ(GET(LK_PASSWORD, 0, C, "\001" "12345678\020"
                 "0123456789abcdef0123456789abcdef0123456789abcde"), GE_FORMAT);
    /* Texts longer than the message, by one and by far. */
    CHECK_EQ(GET(LK_BYE, 0, C, "\001\003ab"), GE_FORMAT);
    CHECK_EQ(GET(LK_BYE, 0, C, "\001\377\377\377\377\017ab"), GE_FORMAT);
    CHECK_EQ(GET(LK_BYE, 0, C, "\001\202\200\004ab"), GE_FORMAT);
    /* Lists: a record that is too long, one with nothing, half a head. */
    CHECK_EQ(GET(LK_OP, 3, C, "\001\001\004\000\002\000a\000"), GE_FORMAT);
    CHECK_EQ(GET(LK_OP, 3, C, "\001\001\003\000\000\000\000"), GE_FORMAT);
    CHECK_EQ(GET(LK_OP, 3, C, "\001\001\002\000\001\000"), GE_FORMAT);
    CHECK_EQ(GET(LK_OP, 3, C, "\001\001\004\000\001\000a\000"), GE_OK);
    /* Names of users, entries, roles. */
    CHECK_EQ(GET(LK_MOVE, 0, C, "\001\001\001\001/"), GE_FORMAT);
    CHECK_EQ(GET(LK_MOVE, 0, C, "\001\001\001\001\n"), GE_FORMAT);
    CHECK_EQ(GET(LK_MOVE, 0, C, "\001\001\001\000"), GE_FORMAT);
    CHECK_EQ(GET(LK_ROLES_SET, 0, C, "\001\001\001\005\001a"), GE_FORMAT);
    CHECK_EQ(GET(LK_ROLES_SET, 0, C, "\001\001\001\004\002a "), GE_FORMAT);
    CHECK_EQ(GET(LK_TRASH, 0, C, "\001\001\004"), GE_FORMAT);
    CHECK_EQ(GET(LK_ROLES, 0, S, "\001\000\001\001a\000"), GE_FORMAT);
    CHECK_EQ(GET(LK_ROLE, 3, S, "\000"), GE_FORMAT);
    /* Slots, forms, reasons. */
    CHECK_EQ(GET(LK_WHO, 3, S, "\000\040"), GE_FORMAT);
    CHECK_EQ(GET(LK_WHO, 3, S, "\002\001"), GE_FORMAT);
    CHECK_EQ(GET(LK_WHO, 3, S, "\001\001\033\001\001a\000"), GE_FORMAT);
    CHECK_EQ(GET(LK_CATCHUP, 3, C, "\001\001\003\000"), GE_FORMAT);
    CHECK_EQ(GET(LK_CATCHUP, 3, C, "\001\001\000"), GE_FORMAT);
    CHECK_EQ(GET(LK_STALE, 3, S, "\001\001"), GE_FORMAT);
    CHECK_EQ(GET(LK_NAK, 3, S, "\001\001\000\377"), GE_FORMAT);
    CHECK_EQ(GET(LK_NAK, 3, S, "\001\001\001\040"), GE_FORMAT);
    CHECK_EQ(GET(LK_PRESENCE, 3, C, "\000\002\001"), GE_FORMAT);
    CHECK_EQ(GET(LK_PRESENCE, 3, C, "\000\377\377\377\377\017\001"),
             GE_FORMAT);
    /* The login: a step that the other side takes, one that there is not. */
    CHECK_EQ(GET(LK_AUTH, 0, S, "\003" "0123456789abcdef"), GE_FORMAT);
    CHECK_EQ(GET(LK_AUTH, 0, C, "\007" "0123456789abcdef"), GE_FORMAT);
    CHECK_EQ(GET(LK_AUTH, 0, S, "\005"), GE_FORMAT);
    CHECK_EQ(GET(LK_AUTH, 0, C, "\006\001a\000"), GE_FORMAT);
    CHECK_EQ(GET(LK_AUTH, 0, S, "\006\001a"), GE_FORMAT);
    CHECK_EQ(GET(LK_AUTH, 0, S, "\006\001,\000"), GE_FORMAT);
    /* HELLO: not GUS, a frame of 255, no None among the protections. */
#define HELLO(a, b, f, p) "GU" a b f "\200\340\001\000\000\000" p \
    "\001\000\001\001\000\000"
    CHECK_EQ(GET(LK_HELLO, 0, C, HELLO("S", "\001\000\001", "\200\002",
                                       "\001\000")), GE_OK);
    CHECK_EQ(GET(LK_HELLO, 0, C, HELLO("T", "\001\000\001", "\200\002",
                                       "\001\000")), GE_FORMAT);
    CHECK_EQ(GET(LK_HELLO, 0, C, HELLO("S", "\001\000\001", "\377\001",
                                       "\001\000")), GE_FORMAT);
    CHECK_EQ(GET(LK_HELLO, 0, C, HELLO("S", "\001\000\001", "\200\002",
                                       "\001\001")), GE_FORMAT);
    CHECK_EQ(GET(LK_HELLO, 0, C, HELLO("S", "\001\000\001", "\200\002",
                                       "\000")), GE_FORMAT);
    CHECK_EQ(GET(LK_HELLO, 0, C, "GUS\001\000\001\200\002\200\340\001"
                 "\000\000\000\001\000\001\001\001\001\000\000"), GE_FORMAT);
    /* Messages that are smaller than frames. */
    CHECK_EQ(GET(LK_HELLO, 0, C, "GUS\001\000\001\200\004\200\002"
                 "\000\000\000\001\000\001\000\001\001\000\000"), GE_FORMAT);
    /* A first copy that goes on behind its end. */
#define OPENED "\000\001\000P\000\000\000\000\000\000\000\001"
    CHECK_EQ(GET(LK_OPENED, 3, S, OPENED "\005\000\000\000\000\000\005"),
             GE_OK);
    CHECK_EQ(GET(LK_OPENED, 3, S, OPENED "\005\000\000\000\000\000\006"),
             GE_FORMAT);
#undef OPENED
    /* Versions: a newer one that speaks ours, one that does not. */
    CHECK_EQ(GET(LK_HELLO, 0, C, HELLO("S", "\002\005\001", "\200\002",
                                       "\001\000")), GE_OK);
    CHECK_EQ(GET(LK_HELLO, 0, C, "GUS\002\000\002?"), GE_VERSION);
    CHECK_EQ(GET(LK_HELLO, 0, C, "GUS\001\000\002"), GE_FORMAT);
    CHECK_EQ(GET(LK_HELLO, 0, S, "GUS\002\000"), GE_VERSION);
#undef HELLO
#undef GET
    /* And out. */
    lev = USUAL;
    (void)example(16);
    m.u.move.name.n = 64;
    m.u.move.name.p = pool;
    memset(pool, 'x', 64);
    CHECK_EQ(lk_msg_size(&m, C, &n), GE_RANGE);
    (void)example(39);
    CHECK_EQ(lk_msg_size(&m, C, &n), GE_UNSUPPORTED);
    m.channel = LK_CHANNELS;
    CHECK_EQ(lk_msg_size(&m, S, &n), GE_UNSUPPORTED);
    (void)example(13);
    m.q = 0;
    CHECK_EQ(lk_msg_frames(&m, C, 256, out, sizeof out, &n), GE_RANGE);
    CHECK_EQ(n, 0);
    (void)example(13);
    CHECK_EQ(lk_msg_frames(&m, C, 255, out, sizeof out, &n), GE_RANGE);
    (void)example(36);
    raw_list(&m.u.doc.ops, out, LK_MSG_MAX - 5, 1);
    CHECK_EQ(lk_msg_size(&m, C, &n), GE_TOOBIG);
}

static void t_entries(void)
{
    LkEntry e;
    LkStr left;
    u16 n = 0, i;

    lev = USUAL;
    npool = 0;
    memset(&e, 0, sizeof e);
    e.role = 1;
    e.type.p = e.name.p = pool;
    memset(pool, 'x', 255);
    /* 1 number, 2 flags and role, 1 and the type, 64 the name, 3 of zero. */
    e.name.n = 63;
    e.type.n = (u16)(LK_ENTRY_MAX - 1 - 2 - 2 - 64 - 3);
    CHECK_EQ(lk_entry_put(&e, out, sizeof out, &n), GE_OK);
    CHECK_EQ(n, LK_ENTRY_MAX);
    e.type.n++;
    CHECK_EQ(lk_entry_put(&e, out, sizeof out, &n), GE_RANGE);
    CHECK_EQ(n, LK_ENTRY_MAX);
    e.type.n = 0;
    CHECK_EQ(lk_entry_put(&e, out, (u16)(n + 10), &n), GE_TOOBIG);
    CHECK_EQ(n, LK_ENTRY_MAX);
    for (i = 1; i < n; i++) {
        left.p = out;
        left.n = i;
        CHECK_EQ(lk_entry_get(&left, &e), GE_FORMAT);
        CHECK_EQ(left.n, i);
    }
    CHECK(lk_user_ok((const u8 *)"ann", 3) && !lk_user_ok((const u8 *)"a:", 2));
    CHECK(!lk_user_ok(pool, 17) && lk_user_ok(pool, 16));
    CHECK(!lk_user_ok((const u8 *)"a b", 3) &&
          lk_user_ok((const u8 *)"a\\b", 3));
    CHECK(!lk_name_ok((const u8 *)"a\\b", 3) &&
          !lk_name_ok((const u8 *)"a:b", 3) &&
          !lk_name_ok((const u8 *)"a\177", 2));
    CHECK(!lk_name_ok(pool, 64) && lk_name_ok((const u8 *)"a b", 3));
}

static void t_version(void)
{
    LkHelloC h;
    u8 a, b;

    memset(&h, 0, sizeof h);
    h.major = h.oldest = LK_MAJOR;
    h.minor = LK_MINOR;
    CHECK(lk_version(&h, &a, &b) == GE_OK && a == LK_MAJOR && b == LK_MINOR);
    h.minor = LK_MINOR + 9;
    CHECK(lk_version(&h, &a, &b) == GE_OK && a == LK_MAJOR && b == LK_MINOR);
    h.major = LK_MAJOR + 1;
    h.minor = 0;
    CHECK(lk_version(&h, &a, &b) == GE_OK && a == LK_MAJOR && b == LK_MINOR);
    h.oldest = LK_MAJOR + 1;
    CHECK_EQ(lk_version(&h, &a, &b), GE_VERSION);
    h.major = h.oldest = LK_OLDEST - 1;
    CHECK_EQ(lk_version(&h, &a, &b), GE_VERSION);
}

/* ---- damage ---- */

static long refused, waits, other, passed;

/* The frames in n bytes at p, as they come: each is refused, or passed over, or
 * understood in full. */
static void hear(const u8 *p, u16 n, int from)
{
    u16 at = 0, used, turns = 0;
    LkRaw r;
    int rc;

    listen_to(256);
    for (;;) {
        rc = lk_read(&rd, p + at, (u16)(n - at), &used, &r);
        at = (u16)(at + used);
        CHECK(at <= n);
        if (rc != 1)
            break;
        CHECK(++turns <= n);
        rc = understood(&r, from);
        if (rc == GE_OK)
            other++;
        else if (rc == GE_UNSUPPORTED)
            passed++;
        else
            refused++;
    }
    if (rc == 0) {
        CHECK_EQ(at, n);
        waits++;
    } else {
        CHECK(rc == GE_FORMAT || rc == GE_NOMEM);
        refused++;
    }
    lk_reader_close(&rd);
}

/* Kinds that end with "all that is left", or may have more. */
static int open_end(int i)
{
    return m.kind == LK_SNAP || m.kind == LK_PUT || m.kind == LK_SECURE ||
           m.kind == LK_ENTRY || m.kind == LK_ROLES || m.kind == LK_NAMES ||
           i == 41;
}

static void t_damage(void)
{
    static u8 sample[300], bad[300];
    u16 n, k, v;
    LkRaw r;
    int i, rc;

    for (i = 0;; i++) {
        lev = USUAL;
        if (example(i) == NULL)
            break;
        CHECK_EQ(lk_msg_frames(&m, side, 256, sample, sizeof sample, &n),
                 GE_OK);
        /* Cut off: the reader waits; with a length that fits it is refused. */
        for (k = 0; k < n; k++) {
            waits = 0;
            hear(sample, k, side);
            CHECK_EQ(waits, 1);
            if (k < 3)
                continue;
            r.kind = m.kind;
            r.channel = m.channel;
            r.p = sample + 3;
            r.n = (u16)(k - 3);
            rc = understood(&r, side);
            if (!open_end(i))
                CHECK_EQ(rc, GE_FORMAT);
        }
        /* Every byte another one. */
        if (i == 0)
            refused = other = passed = 0;
        for (k = 0; k < n; k++)
            for (v = 1; v < 256; v = (u16)(v + EVERY)) {
                memcpy(bad, sample, n);
                bad[k] = (u8)(bad[k] ^ v);
                hear(bad, n, side);
            }
    }
    printf("damage: %ld refused, %ld passed over, %ld understood\n", refused,
           passed, other);
    CHECK(refused > 100 && other > 100 && passed > 10);
    CHECK_EQ(mem_used(), 0);
}

/* Bytes of chance: nothing but; behind a head that is right; and messages with
 * some bytes changed. */
static void t_random(void)
{
    static u8 b[600];
    u16 n, k, i;
    long t;
    int count = 0;

    lev = USUAL;
    while (example(count) != NULL)
        count++;
    refused = waits = other = passed = 0;
    for (t = 0; t < RANDOM; t++) {
        seed = (u32)t * 2654435761UL + 7;
        for (i = 0; i < 4; i++)
            (void)rnd(2);
        lev = rnd(2) ? USUAL : SMALL;
        (void)example(rnd((u16)count));
        switch (rnd(3)) {
        case 0:
            n = rnd(300);
            for (i = 0; i < n; i++)
                b[i] = (u8)rnd(256);
            break;
        case 1:
            n = rnd(3) ? rnd(30) : rnd(250);
            k = (u16)lk_frame_head(b, m.kind | (rnd(9) ? 0 : LK_MORE),
                                   m.channel, n);
            for (i = 0; i < n; i++)
                b[k + i] = (u8)(rnd(3) ? rnd(6) : rnd(256));
            n = (u16)(n + k);
            break;
        default:
            CHECK_EQ(lk_msg_frames(&m, side, 256, b, sizeof b, &n), GE_OK);
            for (i = rnd(4); i < 4; i++)
                b[rnd(n)] = (u8)rnd(256);
            break;
        }
        hear(b, n, rnd(20) ? side : !side);
    }
    printf("random: %ld refused, %ld passed over, %ld understood, %ld not "
           "complete\n", refused, passed, other, waits);
    CHECK(refused > RANDOM / 10 && other > RANDOM / 50);
    CHECK_EQ(mem_used(), 0);
}

/* ---- DocMsg ---- */

static int same_list(const DocOps *a, const DocOps *b)
{
    int rc;

    if (a->len != b->len || a->n != b->n)
        return 0;
    if (a->len == 0)
        return 1;
    rc = memcmp(mem_lock(a->h), mem_lock(b->h), a->len) == 0;
    mem_unlock(a->h);
    mem_unlock(b->h);
    return rc;
}

/* d over the line, in parts that are cut by chance; *len gets what it takes. */
static int over(const DocMsg *d, int slot, DocMsg *to, int *who, u16 *len)
{
    LkMsg x;
    LkRaw r;
    u16 at = 0, k, used;
    int from = d->kind <= DOC_M_CATCHUP ? C : S, rc;

    lk_doc_put(&x, d, 3, slot);
    rc = lk_msg_frames(&x, from, 256, out, sizeof out, len);
    CHECK_EQ(rc, GE_OK);
    if (rc != GE_OK)
        return 0;
    listen_to(256);
    do {
        k = (u16)(1 + rnd(200));
        rc = lk_read(&rd, out + at, GUS_MIN(k, (u16)(*len - at)), &used, &r);
        at = (u16)(at + used);
    } while (rc == 0 && at < *len);
    CHECK_EQ(rc, 1);
    CHECK_EQ(at, *len);
    if (rc == 1)
        rc = lk_msg_get(&x, &r, from);
    CHECK_EQ(rc, GE_OK);
    if (rc == GE_OK)
        rc = lk_doc_get(to, &x, "");
    CHECK_EQ(rc, GE_OK);
    *who = x.u.doc.slot;
    lk_reader_close(&rd);
    if (rc != GE_OK)
        return 0;
    CHECK(to->kind == d->kind && to->rev == d->rev && to->seq == d->seq);
    CHECK(to->sum == d->sum && to->why == d->why && to->most == d->most);
    CHECK(same_list(&to->ops, &d->ops) && same_list(&to->names, &d->names) &&
          same_list(&to->notes, &d->notes));
    return 1;
}

static void t_docmsg(void)
{
    static u8 op[900];
    DocMsg d, e;
    LkMsg x;
    u16 len, i;
    int kind, who;

    memset(op, 'z', sizeof op);
    for (kind = DOC_M_OP; kind <= DOC_M_CHECK; kind++) {
        memset(&d, 0, sizeof d);
        d.who = "";
        d.kind = (u8)kind;
        d.rev = 77;
        if (kind != DOC_M_CHECK)
            d.seq = 300;
        else
            d.sum = 0x80000001UL;
        if (kind == DOC_M_NAK)
            d.why = DOC_XF_REFUSE;
        if (kind == DOC_M_STALE)
            d.why = GE_NOTFOUND;
        if (kind == DOC_M_CATCHUP)
            d.most = 256;
        if (kind == DOC_M_OP || kind == DOC_M_REMOTE)
            for (i = 0; i < 20; i++)
                CHECK_EQ(doc_ops_add(&d.ops, op, (u16)(1 + 47 * i), 1), GE_OK);
        if (kind == DOC_M_REMOTE)
            CHECK_EQ(doc_ops_add(&d.notes, op, 4, 0), GE_OK);
        if (over(&d, 5, &e, &who, &len)) {
            CHECK_EQ(who, kind == DOC_M_REMOTE || kind == DOC_M_NAK ? 5 : 0);
            lk_doc_free(&e);
        }
        if (kind == DOC_M_NAK) {
            d.why = GE_PERM;
            if (over(&d, LK_NOBODY, &e, &who, &len))
                CHECK_EQ(who, LK_NOBODY);
        }
        lk_doc_free(&d);
        CHECK_EQ(mem_used(), 0);
    }
    lev = USUAL;
    (void)example(7);
    CHECK_EQ(lk_doc_get(&d, &m, ""), GE_RANGE);
    d.kind = DOC_M_CHECK;
    lk_doc_put(&x, &d, 1, 0);
    CHECK_EQ(x.kind, LK_CHECK);
}

/* The REMOTE of a batch: where the notes, and where all of it, no longer fit. */
static void t_fits(void)
{
    u16 size, notes = 0, ops = 0;
    int i, rc;

    CHECK_EQ(lk_remote_fits(11, 0, 0, LK_MSG_MAX), 1);
    CHECK_EQ(lk_remote_fits(65535U, 65535U, 65535U, LK_MSG_MAX), GE_TOOBIG);
    while (lk_remote_fits(16576, 9216, notes, LK_MSG_MAX) == 1)
        notes++;
    CHECK_EQ(lk_remote_fits(16576, 9216, notes, LK_MSG_MAX), 0);
    while (lk_remote_fits(ops, 9216, notes, LK_MSG_MAX) != GE_TOOBIG)
        ops++;
    /* What it allows can be sent with the largest numbers, and nothing that it
     * refuses could; i 0: with notes, 1: without. */
    for (i = 0; i < 2; i++) {
        memset(&m, 0, sizeof m);
        m.kind = LK_REMOTE;
        m.channel = 3;
        m.u.doc.rev = m.u.doc.seq = m.u.doc.first = 0xFFFFFFFFUL;
        m.u.doc.has_first = 1;
        raw_list(&m.u.doc.ops, out, (u16)(i == 0 ? 16576 : ops - 1), 1);
        raw_list(&m.u.doc.names, out, 9216, 1);
        raw_list(&m.u.doc.notes, out, (u16)(i == 0 ? notes - 1 : 0), 1);
        rc = lk_msg_size(&m, S, &size);
        CHECK_EQ(rc, GE_OK);
        CHECK_EQ(size, LK_MSG_MAX);
        if (i == 0)
            m.u.doc.notes.len++;
        else
            m.u.doc.ops.len++;
        CHECK_EQ(lk_msg_size(&m, S, &size), GE_TOOBIG);
    }
}

/* ================= real documents ================= */

#ifdef GUS_HOST
/* The sessions of t_xf.h with all their messages over frames, and the sizes of
 * what real editors make (server.md, 1.7). */

static void none(Doc *d) { }
static void no_change(Doc *d, int who) { }
static int no_others(Doc *d, int who, int after) { return 1; }
static u32 all_of(Doc *d) { return doc_type(d)->checksum(doc_model(d)); }
static int fine(Doc *d) { return 1; }
static void took(int c) { }

static const XfType text_type = {
    "write", &ed_doctype_write, none, none, no_change, no_others, all_of, fine,
    took, none
};
static const XfType calc_type = {
    "calc", &ca_doctype, none, none, no_change, no_others, all_of, fine,
    took, none
};

/* What is in a queue goes over the line; returns the size of the last. */
static u16 wire(XfMail *q)
{
    DocMsg e;
    int c, slot, who;
    u16 len = 0;

    for (; q != NULL; q = q->next) {
        slot = LK_NOBODY;
        for (c = 0; c < xf_n; c++)
            if (strcmp(q->who, xf_name[c]) == 0)
                slot = xf_c[c].no;
        q->m.who = q->who;
        if (!over(&q->m, slot, &e, &who, &len))
            continue;
        lk_doc_free(&q->m);
        q->m = e;
        if (e.kind == DOC_M_REMOTE || e.kind == DOC_M_NAK)
            CHECK_EQ(who, slot);
    }
    return len;
}

/* The size of the first one in a queue as it is in a session that has gone on
 * for a while: revisions and batches of 2 bytes. */
static u16 size_of(const XfMail *q)
{
    DocMsg d = q->m;
    LkMsg x;
    u16 len;

    d.rev = 1000;
    if (d.seq != 0)
        d.seq = 1211;
    lk_doc_put(&x, &d, 3, 2);
    CHECK_EQ(lk_msg_frames(&x, d.kind <= DOC_M_CATCHUP ? C : S, 1024, out,
                           sizeof out, &len), GE_OK);
    return len;
}

/* What client 0 has changed goes to the server and to client 1: the sizes. */
static void pass_on(const char *what, int op, int remote)
{
    xf_send(0);
    CHECK(xf_to != NULL && xf_to->next == NULL);
    if (xf_to == NULL)
        return;
    printf("%s: OP %d", what, size_of(xf_to));
    CHECK_EQ(size_of(xf_to), op);
    (void)wire(xf_to);
    xf_server_step();
    CHECK(xf_c[0].in != NULL && xf_c[1].in != NULL);
    if (xf_c[0].in == NULL || xf_c[1].in == NULL)
        return;
    printf(", ACK %d, REMOTE %d\n", size_of(xf_c[0].in), size_of(xf_c[1].in));
    CHECK_EQ(size_of(xf_c[0].in), 7);
    CHECK_EQ(size_of(xf_c[1].in), remote);
    (void)wire(xf_c[0].in);
    (void)wire(xf_c[1].in);
    xf_quiet();
}

static u8 op[DOC_OP_MAX];

static int type_at(int c, u32 pos, const char *s, int flags)
{
    return doc_apply(xf_c[c].d, op, tx_op_insert(op, sizeof op, pos,
                     (const u8 *)s, (u16)strlen(s), 0), flags);
}

/* Client c enters a text into a cell of column B. */
static void enter(int c, u16 row, const char *s)
{
    CaEdit e;
    FmCell at;

    at.sheet = ((CaBook *)doc_model(xf_c[c].d))->order[0];
    at.row = (u16)(row - 1);
    at.col = 1;
    ca_begin(&e, xf_c[c].d);
    CHECK_EQ(ca_type(&e, &at, s, NULL), GE_OK);
    CHECK_EQ(ca_end(&e), GE_OK);
}

static void t_sizes(void)
{
    static char big[1001];

    xf = &text_type;
    xf_strict = 1;
    memset(big, 'm', 1000);
    CHECK(xf_open(2));
    CHECK_EQ(type_at(0, 0, big, 0), GE_OK);
    xf_quiet();
    CHECK_EQ(type_at(0, 500, "a", 0), GE_OK);
    pass_on("a letter", 19, 20);
    CHECK_EQ(type_at(0, 500, "a", 0), GE_OK);
    CHECK_EQ(type_at(0, 501, "b", DOC_JOIN), GE_OK);
    pass_on("two letters", 20, 21);
    xf_same();
    xf_close();
    xf = &calc_type;
    CHECK(xf_open(2));
    enter(0, 7, "1234.5");
    pass_on("a number", 28, 29);
    enter(0, 8, "Office paper");
    pass_on("a label of 12", 33, 34);
    enter(0, 9, "=SUM(B1:B8)");
    pass_on("=SUM(B1:B8)", 32, 33);
    enter(0, 10, "=ROUND(B7*1.19,2)");
    pass_on("=ROUND(B7*1.19,2)", 41, 42);
    xf_same();
    xf_close();
}

/* Three people at once, with conflicts, for a while. */
static void t_session(void)
{
    int i, c;
    char s[9];
    u32 len;

    for (xf = &text_type;; xf = &calc_type) {
        xf_strict = 1;
        xf_state = 4711;
        CHECK(xf_open(3));
        for (i = 0; i < 3000 && !xf_bad; i++) {
            c = xf_rnd(3);
            switch (xf_rnd(5)) {
            case 0:
                gus_fmt(s, sizeof s, "%u", xf_rnd(30000));
                if (xf == &calc_type) {
                    enter(c, (u16)(1 + xf_rnd(5)), s);
                } else {
                    len = tx_len(((TxDoc *)doc_model(xf_c[c].d))->text);
                    CHECK_EQ(type_at(c, xf_rnd((u16)len), s, 0), GE_OK);
                }
                break;
            case 1:
                xf_send(c);
                break;
            case 2:
            case 3:
                (void)wire(xf_to);
                xf_server_step();
                break;
            default:
                (void)wire(xf_c[c].in);
                xf_client_step(c);
                break;
            }
        }
        xf_quiet();
        xf_same();
        CHECK(!xf_bad);
        CHECK(doc_srv_rev(xf_s) > 100);
        xf_close();
        if (xf == &calc_type)
            break;
    }
}
#endif

/* The sizes of other common messages in server.md, 1.7 and 1.8. */
static void t_common(void)
{
    static const struct { u8 example, bytes; } want[] = {
        { 0, 38 }, { 1, 37 }, { 7, 4 }, { 24, 18 }, { 26, 18 }, { 27, 29 },
        { 36, 19 }, { 38, 11 }, { 39, 7 }, { 40, 20 }, { 45, 7 }, { 46, 9 },
        { 48, 10 }, { 49, 8 }, { 50, 9 }, { 51, 22 }
    };
    u16 n;
    int i;

    lev = USUAL;
    for (i = 0; i < (int)GUS_COUNT(want); i++) {
        (void)example(want[i].example);
        CHECK_EQ(lk_msg_frames(&m, side, 256, out, sizeof out, &n), GE_OK);
        CHECK_EQ(n, want[i].bytes);
    }
}

int main(void)
{
#ifdef GUS_HOST
    CHECK_EQ(mem_init(1000000UL, 300000UL, 0), GE_OK);
#else
    CHECK_EQ(mem_init(100000UL, 60000UL, 0), GE_OK);
#endif
    GT_RUN(t_bytes);
    GT_RUN(t_round);
    GT_RUN(t_fields);
    GT_RUN(t_splits);
    GT_RUN(t_frames);
    GT_RUN(t_closing);
    GT_RUN(t_nomem);
    GT_RUN(t_values);
    GT_RUN(t_entries);
    GT_RUN(t_version);
    GT_RUN(t_damage);
    GT_RUN(t_random);
    GT_RUN(t_docmsg);
    GT_RUN(t_fits);
    GT_RUN(t_common);
#ifdef GUS_HOST
    GT_RUN(t_sizes);
    GT_RUN(t_session);
#endif
    CHECK_EQ(mem_check(), GE_OK);
    CHECK_EQ(mem_locks(), 0);
    mem_shutdown();
    return GT_END();
}
