/* t_scr_key.c -- the decoder for terminal input. */
#include "gus.h"
#include "gusos.h"
#include "gusscr.h"
#include "guschar.h"
#include "gtest.h"

#define C SK_CTRL
#define S SK_SHIFT
#define A SK_ALT
#define F(n) (SK_F1 + (n) - 1)
#define ALL 7           /* tiers, as a bit mask */
#define T01 3
#define T1 2
#define T2 4

typedef struct Case {
    const char *in;
    u16 key;            /* 0: no event */
    u8 tiers;
} Case;

static const Case cases[] = {
    { "a", 'a', ALL }, { "~", '~', ALL }, { " ", ' ', ALL },
    { "\r", SK_ENTER, ALL }, { "\t", SK_TAB, ALL }, { "\b", SK_BKSP, ALL },
    { "\177", SK_BKSP, ALL }, { "\001", C | 'A', ALL },
    { "\032", C | 'Z', ALL }, { "\n", C | 'J', ALL },
    { "\023", C | 'S', ALL }, { "\021", C | 'Q', ALL },
    { "\033x", A | 'x', ALL }, { "\033X", A | 'X', ALL },
    { "\0331", A | '1', ALL }, { "\033\r", A | SK_ENTER, ALL },
    { "\033\177", A | SK_BKSP, ALL }, { "\033\001", A | C | 'A', ALL },
    { "\033OP", SK_PF1, T01 }, { "\033OQ", SK_PF2, T01 },
    { "\033OR", SK_PF3, T01 }, { "\033OS", SK_PF4, T01 },
    { "\033OP", F(1), T2 }, { "\033OQ", F(2), T2 },
    { "\033OR", F(3), T2 }, { "\033OS", F(4), T2 },
    { "\033[A", SK_UP, ALL }, { "\033[B", SK_DOWN, ALL },
    { "\033[C", SK_RIGHT, ALL }, { "\033[D", SK_LEFT, ALL },
    { "\033OA", SK_UP, ALL }, { "\033OB", SK_DOWN, ALL },
    { "\033OC", SK_RIGHT, ALL }, { "\033OD", SK_LEFT, ALL },
    { "\033[H", SK_HOME, ALL }, { "\033[F", SK_END, ALL },
    { "\033OH", SK_HOME, ALL }, { "\033OF", SK_END, ALL },
    { "\033[1~", SK_HOME, ALL }, { "\033[2~", SK_INS, ALL },
    { "\033[3~", SK_DEL, ALL }, { "\033[4~", SK_END, ALL },
    { "\033[5~", SK_PGUP, ALL }, { "\033[6~", SK_PGDN, ALL },
    { "\033[7~", SK_HOME, ALL }, { "\033[8~", SK_END, ALL },
    { "\033[11~", F(1), ALL }, { "\033[14~", F(4), ALL },
    { "\033[15~", F(5), ALL }, { "\033[17~", F(6), ALL },
    { "\033[18~", F(7), ALL }, { "\033[19~", F(8), ALL },
    { "\033[20~", F(9), ALL }, { "\033[21~", SK_F10, ALL },
    { "\033[23~", F(11), 5 }, { "\033[23~", SK_ESC, T1 }, { "\033[24~", SK_F12, ALL },
    { "\033[28~", F(1), T1 }, { "\033[29~", SK_F10, T1 },
    { "\033[[A", F(1), ALL }, { "\033[[E", F(5), ALL },
    { "\033[Z", S | SK_TAB, ALL },
    { "\033[1;2A", S | SK_UP, ALL }, { "\033[1;5D", C | SK_LEFT, ALL },
    { "\033[1;3C", A | SK_RIGHT, ALL },
    { "\033[1;6B", C | S | SK_DOWN, ALL },
    { "\033[1;8H", A | C | S | SK_HOME, ALL },
    { "\033[3;5~", C | SK_DEL, ALL }, { "\033[21;2~", S | SK_F10, ALL },
    { "\033[1;2P", S | F(1), T2 }, { "\033O2Q", S | F(2), T2 },
    { "\033O5S", C | F(4), T2 },      /* Konsole */
    { "\033O1;5R", C | F(3), T2 },
    { "\033[a", S | SK_UP, T2 }, { "\033Oc", C | SK_RIGHT, T2 },
    { "\033[3^", C | SK_DEL, T2 }, { "\033[2$", S | SK_INS, T2 },
    { "\033OM", SK_KP_ENTER, ALL }, { "\033Oq", '1', ALL },
    { "\033On", '.', ALL }, { "\033Ol", ',', ALL }, { "\033Om", '-', ALL },
    { "\033O!", A | 'O', ALL },
    { "\033[99~", 0, ALL }, { "\033[I", 0, ALL }, { "\033[?1;2h", 0, ALL },
    { "\033[111111111111111111111;22;33m", 0, ALL },
    /* The long forms: of modifyOtherKeys, and of the kitty protocol. */
    { "\033[27;5;105~", C | 'I', T2 }, { "\033[27;5;109~", C | 'M', T2 },
    { "\033[27;5;104~", C | 'H', T2 }, { "\033[27;5;13~", C | SK_ENTER, T2 },
    { "\033[27;2;13~", S | SK_ENTER, T2 }, { "\033[27;5;9~", C | SK_TAB, T2 },
    { "\033[27;6;9~", C | S | SK_TAB, T2 }, { "\033[27;5;32~", C | ' ', T2 },
    { "\033[27;5;115~", C | 'S', T2 }, { "\033[27;3;120~", A | 'x', T2 },
    { "\033[27;4;120~", A | 'X', T2 }, { "\033[27;5;92~", C | '\\', T2 },
    { "\033[105;5u", C | 'I', T2 }, { "\033[109;5u", C | 'M', T2 },
    { "\033[104;5u", C | 'H', T2 }, { "\033[27u", SK_ESC, T2 },
    { "\033[9;5u", C | SK_TAB, T2 }, { "\033[13;5u", C | SK_ENTER, T2 },
    { "\033[127;5u", C | SK_BKSP, T2 }, { "\033[127;3u", A | SK_BKSP, T2 },
    { "\033[97:65;2u", 'A', T2 }, { "\033[53:37;4u", A | '%', T2 },
    { "\033[45:95;6u", C | '_', T2 }, { "\033[120;3u", A | 'x', T2 },
    { "\033[115;133u", C | 'S', T2 },       /* NumLock is on */
    { "\033[57400u", '1', T2 }, { "\033[57414u", SK_KP_ENTER, T2 },
    { "\033[57441;2u", 0, T2 }              /* Shift by itself */
};

static ScrKeyDec dec;

/* Feeds in[0..n) in one call per piece cut at `split`; keeps the first
 * event and returns how many there were. */
static int decode(const char *in, int split, ScrEvent *first)
{
    int len = (int)strlen(in), pos = 0, end, events = 0;
    ScrEvent ev;
    u16 used;

    memset(first, 0, sizeof *first);
    while (pos < len) {
        end = pos < split ? split : len;
        while (scr_keydec_feed(&dec, (const u8 *)in + pos, (u16)(end - pos),
                               &used, &ev)) {
            pos += used;
            if (events++ == 0)
                *first = ev;
        }
        pos += used;
        CHECK_EQ(pos, end);
        if (pos != end)
            break;
    }
    return events;
}

static void test_keys(void)
{
    const Case *c;
    ScrEvent ev;
    int tier, split, n, want;
    u16 i;

    for (i = 0; i < GUS_COUNT(cases); i++) {
        c = &cases[i];
        for (tier = 0; tier < 3; tier++) {
            if (!(c->tiers & (1 << tier)))
                continue;
            scr_keydec_init(&dec, tier);
            for (split = 0; split < (int)strlen(c->in); split++) {
                n = decode(c->in, split, &ev);
                /* Alt+O and then the character itself */
                want = strcmp(c->in, "\033O!") == 0 ? 2 : c->key != 0;
                CHECK_EQ(n, want);
                CHECK_EQ(ev.key, c->key);
                CHECK_EQ(dec.len, 0);
                if (n != want || ev.key != c->key)
                    printf("  case %d: ESC%s\n", (int)i, c->in + 1);
            }
        }
    }
}

/* Keys of one kind of terminal only. */
static void test_kinds(void)
{
    ScrEvent ev;
    u16 used;

    /* Byte 0 is Ctrl+Space, and line noise on a serial terminal. */
    scr_keydec_init(&dec, 2);
    CHECK_EQ(scr_keydec_feed(&dec, (const u8 *)"\0", 1, &used, &ev), 1);
    CHECK_EQ(ev.key, C | ' ');
    CHECK_EQ(scr_keydec_feed(&dec, (const u8 *)"\0", 0, &used, &ev), 0);
    scr_keydec_init(&dec, 1);
    CHECK_EQ(scr_keydec_feed(&dec, (const u8 *)"\0", 1, &used, &ev), 0);
    CHECK_EQ(used, 1);
    /* Shift+Tab of the Linux console; elsewhere this is Alt+Tab. */
    scr_keydec_init(&dec, 2);
    CHECK_EQ(decode("\033\t", 0, &ev), 1);
    CHECK_EQ(ev.key, A | SK_TAB);
    dec.console = 1;
    CHECK_EQ(decode("\033\t", 0, &ev), 1);
    CHECK_EQ(ev.key, S | SK_TAB);
    /* The first key in the long form tells that the terminal has it. */
    CHECK_EQ(dec.long_keys, 0);
    CHECK_EQ(decode("\033[3;5~", 0, &ev), 1);
    CHECK_EQ(dec.long_keys, 0);
    CHECK_EQ(decode("\033[105;5u", 0, &ev), 1);
    CHECK_EQ(dec.long_keys, 1);
}

static void test_stream(void)
{
    static const char in[] = "a\033[A\033\033[Bb\033[\001c";
    static const u16 want[] = {
        'a', SK_UP, SK_ESC, SK_DOWN, 'b', C | 'A', 'c'
    };
    ScrEvent ev;
    u16 used, pos = 0, n = 0;

    scr_keydec_init(&dec, 0);
    while (scr_keydec_feed(&dec, (const u8 *)in + pos,
                           (u16)(sizeof in - 1 - pos), &used, &ev)) {
        pos = (u16)(pos + used);
        if (n < GUS_COUNT(want))
            CHECK_EQ(ev.key, want[n]);
        n++;
    }
    CHECK_EQ(n, GUS_COUNT(want));
    CHECK_EQ(pos + used, sizeof in - 1);
}

/* Characters above 127, as each kind of terminal sends them, cut at every
 * byte. U+... in `u`: GUS has none for it. */
typedef struct High {
    const char *in;
    u16 key;
    u32 u;
    u8 set, n;                  /* events */
} High;

static const High highs[] = {
    { "\303\251", 0xE9, 0, CH_UTF8, 1 },
    { "\342\202\254", 0x80, 0, CH_UTF8, 1 },           /* the euro */
    { "\342\200\224", 0x97, 0, CH_UTF8, 1 },           /* a long dash */
    { "\302\240", 0xA0, 0, CH_UTF8, 1 },
    { "\305\231", 0, 0x159, CH_UTF8, 1 },              /* r with caron */
    { "\360\237\230\200", 0, 0x1F600UL, CH_UTF8, 1 },
    { "\302\205", 0, 0x85, CH_UTF8, 1 },               /* a control character */
    { "\303\251\303\250", 0xE9, 0, CH_UTF8, 2 },
    { "\033\303\251", SK_ESC, 0, CH_UTF8, 2 },
    { "\303a", 0, 0, CH_UTF8, 2 },                     /* broken, then a */
    { "\251a", 'a', 0, CH_UTF8, 1 },
    { "\355\240\200a", 0, 0, CH_UTF8, 2 },             /* half of a pair */
    { "\300\200a", 0, 0, CH_UTF8, 2 },
    { "\364\220\200\200a", 0, 0, CH_UTF8, 2 },
    { "\351", 0xE9, 0, CH_LATIN1, 1 },
    { "\240", 0xA0, 0, CH_LATIN1, 1 },
    { "\233", 0, 0, CH_LATIN1, 1 },
    { "\351", 0, 0, CH_ASCII, 1 }
};

static void test_high(void)
{
    const High *h;
    ScrEvent ev;
    int split, n;
    u16 i;

    for (i = 0; i < GUS_COUNT(highs); i++) {
        h = &highs[i];
        for (split = 0; split < (int)strlen(h->in); split++) {
            scr_keydec_init(&dec, 2);
            dec.set = h->set;
            n = decode(h->in, split, &ev);
            CHECK_EQ(n, h->n);
            CHECK_EQ(ev.type, h->key ? SCR_EV_KEY : SCR_EV_NOCHAR);
            CHECK(h->key ? ev.key == h->key
                  : (((u32)(u16)ev.x << 16) | ev.key) == h->u);
            CHECK_EQ(dec.len, 0);
            if (n != h->n)
                printf("  case %d, cut at %d\n", (int)i, split);
        }
    }
    /* The long form of a key (xterm, kitty): a letter that GUS has not. */
    scr_keydec_init(&dec, 2);
    dec.set = CH_UTF8;
    for (split = 0; split < 12; split++) {
        CHECK_EQ(decode("\033[322:321;2u", split, &ev), 1);
        CHECK(ev.type == SCR_EV_NOCHAR && ev.key == 0x141);
        CHECK_EQ(decode("\033[27;2;128512~", split, &ev), 1);
        CHECK(ev.type == SCR_EV_NOCHAR && ev.x == 1 && ev.key == 0xF600);
        CHECK_EQ(decode("\033[57358u\033[322;5u", split, &ev), 0); /* CapsLock */
    }
    /* One that stays unfinished. */
    dec.set = CH_UTF8;
    CHECK_EQ(decode("\342\202", 0, &ev), 0);
    CHECK_EQ(scr_keydec_timeout(&dec, &ev), 1);
    CHECK_EQ(ev.type, SCR_EV_NOCHAR);
    CHECK_EQ(scr_keydec_timeout(&dec, &ev), 0);
    CHECK_EQ(dec.len, 0);
}

/* A letter and an accent of its own make one character, if they come
 * together. */
static void test_joined(void)
{
    ScrEvent ev;

    scr_keydec_init(&dec, 2);
    dec.set = CH_UTF8;
    CHECK_EQ(decode("e\314\201", 0, &ev), 1);
    CHECK_EQ(ev.key, 0xE9);
    CHECK_EQ(decode("e\314\201", 2, &ev), 1);
    CHECK_EQ(ev.key, 0xE9);
    CHECK_EQ(decode("C\314\247", 0, &ev), 1);
    CHECK_EQ(ev.key, 0xC7);
    CHECK_EQ(decode("s\314\214", 0, &ev), 1);
    CHECK_EQ(ev.key, 0x9A);
    CHECK_EQ(decode("x\314\201", 0, &ev), 2);          /* there is none */
    CHECK_EQ(ev.key, 'x');
    CHECK_EQ(decode("ab", 0, &ev), 2);
    CHECK_EQ(ev.key, 'a');
}

/* The place of the cursor is not Shift+F3, which looks nearly the same. */
static void test_reply(void)
{
    ScrEvent ev;

    scr_keydec_init(&dec, 2);
    CHECK_EQ(decode("\033[2;3R", 0, &ev), 1);
    CHECK_EQ(ev.type, SCR_EV_REPLY);
    CHECK_EQ(ev.y, 3);
    /* What it is; the list may be longer than the buffer. */
    CHECK_EQ(decode("\033[?1;2c", 0, &ev), 1);
    CHECK(ev.type == SCR_EV_REPLY && ev.key == 'c' && ev.x == 1);
    CHECK_EQ(decode("\033[?64;1;2;6;9;15;16;17;18;21;22;28ca", 0, &ev), 2);
    CHECK(ev.type == SCR_EV_REPLY && ev.key == 'c' && ev.x == 64);
    CHECK_EQ(decode("b", 0, &ev), 1);
    CHECK_EQ(decode("\033[1;2R", 0, &ev), 1);
    CHECK_EQ(ev.key, S | F(3));
}

static void test_timeout(void)
{
    ScrEvent ev;
    u16 used;

    scr_keydec_init(&dec, 0);
    CHECK_EQ(scr_keydec_timeout(&dec, &ev), 0);
    CHECK_EQ(decode("\033", 0, &ev), 0);
    CHECK_EQ(dec.len, 1);
    CHECK_EQ(scr_keydec_timeout(&dec, &ev), 1);
    CHECK_EQ(ev.type, SCR_EV_KEY);
    CHECK_EQ(ev.key, SK_ESC);
    CHECK_EQ(scr_keydec_timeout(&dec, &ev), 0);
    CHECK_EQ(decode("\033O", 0, &ev), 0);
    CHECK_EQ(scr_keydec_timeout(&dec, &ev), 1);
    CHECK_EQ(ev.key, A | 'O');
    CHECK_EQ(decode("\033[", 0, &ev), 0);
    CHECK_EQ(scr_keydec_timeout(&dec, &ev), 1);
    CHECK_EQ(ev.key, A | '[');

    /* An unfinished sequence becomes keys, in order with later input. */
    CHECK_EQ(decode("\033[1;", 0, &ev), 0);
    CHECK_EQ(scr_keydec_timeout(&dec, &ev), 1);
    CHECK_EQ(ev.key, A | '[');
    CHECK_EQ(scr_keydec_feed(&dec, NULL, 0, &used, &ev), 1);
    CHECK_EQ(ev.key, '1');
    CHECK_EQ(scr_keydec_feed(&dec, (const u8 *)"z", 1, &used, &ev), 1);
    CHECK_EQ(ev.key, ';');
    CHECK_EQ(used, 0);
    CHECK_EQ(scr_keydec_feed(&dec, (const u8 *)"z", 1, &used, &ev), 1);
    CHECK_EQ(ev.key, 'z');

    /* Half a mouse report and an over-long sequence are dropped. */
    CHECK_EQ(decode("\033[<0;1", 0, &ev), 0);
    CHECK_EQ(scr_keydec_timeout(&dec, &ev), 0);
    CHECK_EQ(decode("\033[1111111111111111111", 0, &ev), 0);
    CHECK_EQ(scr_keydec_timeout(&dec, &ev), 0);
    CHECK_EQ(decode("k", 0, &ev), 1);
    CHECK_EQ(ev.key, 'k');
}

static void mouse(const char *in, u8 what, u8 button, int x, int y, u16 mods)
{
    ScrEvent ev;
    int split;

    scr_keydec_init(&dec, 2);
    for (split = 0; split < (int)strlen(in); split++) {
        CHECK_EQ(decode(in, split, &ev), what != 0);
        CHECK_EQ(ev.type, what ? SCR_EV_MOUSE : 0);
        if (what == 0)
            continue;
        CHECK_EQ(ev.mouse, what);
        CHECK_EQ(ev.button, button);
        CHECK(ev.x == x && ev.y == y);
        CHECK_EQ(ev.key, mods);
    }
}

static void test_mouse(void)
{
    mouse("\033[<0;1;1M", SM_PRESS, 1, 0, 0, 0);
    mouse("\033[<0;80;24m", SM_RELEASE, 1, 79, 23, 0);
    mouse("\033[<1;5;6M", SM_PRESS, 3, 4, 5, 0);
    mouse("\033[<2;200;100M", SM_PRESS, 2, 199, 99, 0);
    mouse("\033[<32;7;8M", SM_MOVE, 1, 6, 7, 0);
    mouse("\033[<64;7;8M", SM_WHEEL_UP, 0, 6, 7, 0);
    mouse("\033[<65;7;8M", SM_WHEEL_DOWN, 0, 6, 7, 0);
    mouse("\033[<4;7;8M", SM_PRESS, 1, 6, 7, S);
    mouse("\033[<16;7;8M", SM_PRESS, 1, 6, 7, C);
    mouse("\033[<35;7;8M", 0, 0, 0, 0, 0);
    mouse("\033[<0;0;8M", 0, 0, 0, 0, 0);
    mouse("\033[M !\"", SM_PRESS, 1, 0, 1, 0);
    mouse("\033[M#!\"", SM_RELEASE, 1, 0, 1, 0);
}

/* Whatever arrives, the decoder takes it all and recovers. */
static void test_garbage(void)
{
#ifdef GUS_HOST
    long i, rounds = 200000L;
#else
    long i, rounds = 3000L;
#endif
    static const char likely[] = "\033\033\033[[O<;;1290AM~m\021";
    u32 seed = 7;
    ScrEvent ev;
    u16 used, r;
    u8 b;

    for (i = 0; i < rounds; i++) {
        seed = seed * 1103515245UL + 12345;
        r = (u16)(seed >> 16);
        b = (u8)(r & 0x100 ? r : (u8)likely[(r & 0xFF) % (sizeof likely - 1)]);
        if (i % 1000 == 0)
            scr_keydec_init(&dec, (int)(i / 1000 % 3));
        if (i % 1000 == 0)
            dec.set = (u8)(i / 1000 % 6);
        used = 0;
        while (scr_keydec_feed(&dec, &b, (u16)(1 - used), &used, &ev))
            if (used == 1)
                b = 0;
        if (dec.len >= sizeof dec.buf)
            break;
        if (r % 50 == 0) {
            while (scr_keydec_timeout(&dec, &ev))
                ;
            if (dec.len != 0)
                break;
        }
    }
    CHECK_EQ(i, rounds);
    while (scr_keydec_timeout(&dec, &ev))
        ;
    CHECK_EQ(decode("\033[A", 0, &ev), 1);
    CHECK_EQ(ev.key, SK_UP);
}

int main(int argc, char **argv)
{
    os_init(argc, argv);
    GT_RUN(test_keys);
    GT_RUN(test_kinds);
    GT_RUN(test_stream);
    GT_RUN(test_high);
    GT_RUN(test_joined);
    GT_RUN(test_reply);
    GT_RUN(test_timeout);
    GT_RUN(test_mouse);
    GT_RUN(test_garbage);
    os_shutdown();
    return GT_END();
}
