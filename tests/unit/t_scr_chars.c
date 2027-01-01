/* t_scr_chars.c -- characters above 127 on each kind of serial terminal: what
 * it is sent, what stands for the rest, and how GUS learns what it has. */
#include "gus.h"
#include "gusmem.h"
#include "gusos.h"
#include "gtest.h"
#include "scr_tt.h"

#define DEF SCR_ATTR(0x07, 0)

/* Zoe paid (euro)5 1/2 for "creme brulee" in Arhus -- +-2 (degree)C. */
static const char said[] = "Zo\353 paid \2005\275 for \223cr\350me br\373l\351e"
    "\224 in \305rhus \227 \2612 \260C.";

static u16 nsent;
static u8 sent[6000];

static void keep(const u8 *s, u16 n)
{
    if (nsent + n <= (int)sizeof sent) {
        memcpy(sent + nsent, s, n);
        nsent = (u16)(nsent + n);
    }
    vterm_feed(&tt_vt, s, n);
}

static int any_high(void)
{
    u16 i;

    for (i = 0; i < nsent; i++)
        if (sent[i] > 127)
            return 1;
    return 0;
}

static void row_is(int y, const char *want)
{
    char buf[81];

    vterm_row_text(&tt_vt, y, buf);
    buf[strlen(want)] = 0;
    CHECK_STR(buf, want);
}

/* All 218 between frames, where the graphics set is in use. */
static void all_of_them(void)
{
    int c, y;

    for (c = 128; c < 256; c++) {
        y = 2 + (c - 128) / 32;
        scr_put(2 + 2 * (c % 32), y, SG_VLINE, DEF);
        scr_put(3 + 2 * (c % 32), y, (u8)c, DEF);
    }
    scr_puts(0, 8, said, DEF);
    scr_fill(0, 9, 30, 1, 0xE9, DEF);   /* worth repeating */
    scr_flush();
    CHECK(vterm_matches_screen(&tt_vt));
    CHECK_EQ(tt_vt.unknown, 0);
}

static void test_utf8(void)
{
    int c;

    tt_set = CH_UTF8;
    CHECK(tt_open("xterm", 80, 24));
    all_of_them();
    for (c = 128; c < 256; c++)
        if (ch_has(CH_UTF8, (u8)c) >= 128)
            CHECK_EQ(vterm_cell(&tt_vt, 3 + 2 * (c % 32), 2 + (c - 128) / 32)
                     ->ch, c);
    row_is(8, said);
    tt_close();
}

static void test_latin1(void)
{
    tt_set = CH_LATIN1;
    CHECK(tt_open("xterm", 80, 24));
    all_of_them();
    row_is(8, "Zo\353 paid E5\275 for \"cr\350me br\373l\351e\" in \305rhus - "
           "\2612 \260C.");
    tt_close();
}

/* No byte above 127 goes to a terminal of which GUS knows nothing. */
static void test_ascii(void)
{
    static const char *const types[] = { "vt100", "vt220", "ansi", "xterm" };
    ScrCaps caps;
    u16 i;

    tt_set = CH_AUTO;
    for (i = 0; i < GUS_COUNT(types); i++) {
        CHECK(tt_open(types[i], 80, 24));
        caps = *scr_caps();
        scr_shutdown();
        nsent = 0;
        scr_tty_redirect(keep, NULL, &caps);
        CHECK_EQ(scr_init(&scr_drv_tty), GE_OK);
        all_of_them();
        /* Degree and plus-minus are in the graphics set of a VT100. */
        row_is(8, i < 2 ? "Zoe paid E5? for \"creme brulee\" in Arhus - \2612 oC."
                        : "Zoe paid E5? for \"creme brulee\" in Arhus - ?2 oC.");
        CHECK(nsent > 300 && !any_high());
        tt_close();
    }
}

/* ---- asking the terminal ---- */

static const char *reply;

static i16 replies(u8 *buf, u16 n, u16 timeout_ms)
{
    const u16 k = (u16)(reply != NULL ? strlen(reply) : 0);

    (void)timeout_ms;
    CHECK(k <= n);
    if (k > 0)
        memcpy(buf, reply, k);
    reply = NULL;
    return (i16)k;
}

/* Opens with CH_AUTO, paints, and lets the terminal answer. */
static void ask(const char *type, const char *answer, u8 want)
{
    ScrCaps caps;
    ScrEvent ev;

    tt_set = CH_AUTO;
    scr_tty_caps(type, &caps);
    caps.charset = CH_AUTO;
    CHECK_EQ(vterm_init(&tt_vt, 80, 24), GE_OK);
    vterm_type(&tt_vt, type);
    nsent = 0;
    scr_tty_redirect(keep, replies, &caps);
    CHECK_EQ(scr_init(&scr_drv_tty), GE_OK);
    scr_puts(0, 8, said, DEF);
    scr_puts(0, 9, "plain", DEF);
    scr_flush();
    CHECK(memcmp(sent + 0, "\033[?1049h", 8) == 0 || type[0] != 'x');
    CHECK_EQ(scr_caps()->charset, CH_ASCII);
    row_is(8, "Zoe paid E5? for ");
    row_is(1, "          ");    /* the question is gone */
    nsent = 0;
    tt_vt.set = want;
    reply = answer;
    /* The answer is no key. */
    CHECK_EQ(scr_read(&ev, 0), 0);
    CHECK_EQ(scr_caps()->charset, want);
    CHECK_EQ(any_high(), want != CH_ASCII);
    /* What is ASCII is not sent again. */
    CHECK(nsent < 150);
    CHECK(vterm_matches_screen(&tt_vt));
    /* A second one, or one that nobody asked for, changes nothing. */
    reply = want == CH_UTF8 ? "\033[2;3R" : "\033[2;2R";
    CHECK_EQ(scr_read(&ev, 0), 0);
    CHECK_EQ(scr_caps()->charset, want);
    /* What was learned stays when everything is painted anew. */
    nsent = 0;
    scr_invalidate();
    scr_flush();
    CHECK_EQ(scr_caps()->charset, want);
    CHECK(vterm_matches_screen(&tt_vt));
    /* Input is read the same way. */
    reply = want == CH_UTF8 ? "\303\251" : "\351";
    CHECK_EQ(scr_read(&ev, 0), 1);
    CHECK_EQ(ev.key, want == CH_ASCII ? 0 : 0xE9);
    tt_close();
}

/* The four signs of table 3-9, Special Graphics Characters, of the VT100 User
 * Guide that are characters: f degree, g plus-minus, } pound, ~ centred dot. */
static void test_signs(void)
{
    static const char signs[] = "\260\261\243\267";
    u16 i;

    tt_set = CH_ASCII;
    CHECK(tt_open("vt100", 80, 24));
    scr_shutdown();
    nsent = 0;
    scr_tty_redirect(keep, NULL, NULL);
    CHECK_EQ(scr_init(&scr_drv_tty), GE_OK);
    scr_flush();
    nsent = 0;
    scr_puts(10, 5, "a", DEF);
    scr_puts(11, 5, signs, DEF);
    scr_puts(15, 5, "f}~", DEF);
    scr_flush();
    CHECK(vterm_matches_screen(&tt_vt));
    sent[nsent] = 0;
    CHECK(strstr((char *)sent, "a\016fg}~\017f}~") != NULL);
    for (i = 0; i < 2; i++)
        CHECK_EQ(vterm_cell(&tt_vt, 12 + (int)i, 5)->ch, i ? 0xA3 : 0xB1);
    tt_close();
}

/* Text with marked stand-ins costs its marks and no more, whether the sequences
 * are built for it or are at hand from the line before; whatever the text
 * is like, in frames, in underlined text and in a colour. */
static void test_marked_text(void)
{
    static const char text[] = "caf\351 cr\350me \374\361 a\347\222\351, \260\351z\351";
    static const ScrAttr attrs[] = { DEF, SCR_ATTR(0x07, SCR_UNDER),
                                     SCR_ATTR(0x1E, SCR_REVERSE) };
    static const char *const types[] = { "vt100", "ansi" };
    static const char want[] = "caf\033[4me\033[m cr\033[4me\033[mme "
        "\033[4mun\033[m a\033[4mc\033[m'\033[4me\033[m, \016f\033[4m\017e"
        "\033[mz\033[4me";
    ScrCaps caps;
    u16 i, k, first;

    tt_set = CH_ASCII;
    for (i = 0; i < GUS_COUNT(types); i++) {
        CHECK(tt_open(types[i], 80, 24));
        caps = *scr_caps();
        scr_shutdown();
        scr_tty_redirect(keep, NULL, &caps);
        CHECK_EQ(scr_init(&scr_drv_tty), GE_OK);
        scr_flush();
        for (k = 0; k < GUS_COUNT(attrs); k++) {
            nsent = 0;
            scr_puts(4, 5 + 3 * (int)k, text, attrs[k]);
            scr_flush();
            CHECK(vterm_matches_screen(&tt_vt));
            first = nsent;
            sent[nsent] = 0;
            if (i == 0 && k == 0)
                CHECK(strstr((char *)sent, want) != NULL);
            scr_puts(4, 6 + 3 * (int)k, text, attrs[k]);
            scr_put(3, 6 + 3 * (int)k, SG_VLINE, attrs[k]);
            scr_puts(40, 6 + 3 * (int)k, text, attrs[k]);
            scr_flush();
            CHECK(vterm_matches_screen(&tt_vt));
            CHECK(nsent - first <= 2 * first + 8);
        }
        CHECK_EQ(tt_vt.unknown, 0);
        tt_close();
    }
}

/* A VT220 in 8 and in 7 bits. */
static void test_dec(void)
{
    static const char *const names[] = { "dec", "dec7" };
    u16 i;

    for (i = 0; i < 2; i++) {
        tt_set = CH_DEC;
        CHECK_EQ(scr_charset_set(names[i]), GE_OK);
        CHECK(tt_open("vt220", 80, 24));
        scr_shutdown();
        tt_vt.set = CH_ASCII;           /* somebody left it so */
        nsent = 0;
        scr_tty_redirect(keep, NULL, scr_caps());
        CHECK_EQ(scr_init(&scr_drv_tty), GE_OK);
        scr_charset_set(names[i]);
        all_of_them();
        CHECK_EQ(tt_vt.set, CH_DEC);
        CHECK_EQ(any_high(), i == 0);
        row_is(8, "Zo\353 paid E5\275 for \"cr\350me br\373l\351e\" in "
               "\305rhus - \2612 \260C.");
        tt_close();
    }
    scr_charset_set("auto");
}

static void test_ask(void)
{
    ask("xterm", "\033[2;2R", CH_UTF8);
    ask("xterm", "\033[2;3R", CH_LATIN1);
    ask("ansi", "\033[2;3R", CH_ASCII);
    /* A VT220, a VT320, a VT420 in full, one that is a VT102 in truth, and an
     * emulator with UTF-8 that says it is a VT220. */
    ask("vt220", "\033[2;3R\033[?62;1;2;6;7;8;9c", CH_DEC);
    ask("vt220", "\033[2;3R\033[?63;1;2;8;9c", CH_LATIN1);
    ask("vt420", "\033[2;3R\033[?64;1;2;7;8;9;15;18;19;21c", CH_LATIN1);
    ask("vt220", "\033[2;3R\033[?6c", CH_ASCII);
    ask("vt220", "\033[2;2R\033[?62;1c", CH_UTF8);
}

/* The user's word counts more than what is found out, and at once. */
static void test_setting(void)
{
    tt_set = CH_ASCII;
    CHECK_EQ(scr_charset_set("auto"), GE_OK);
    CHECK(tt_open("vt220", 80, 24));
    scr_puts(0, 8, said, DEF);
    scr_flush();
    CHECK_EQ(scr_charset_set("utf8"), GE_OK);
    tt_vt.set = CH_UTF8;
    scr_flush();
    row_is(8, said);
    CHECK(vterm_matches_screen(&tt_vt));
    CHECK_EQ(scr_charset_set("auto"), GE_OK);
    scr_flush();
    row_is(8, "Zoe paid E5? for ");
    CHECK_EQ(scr_charset_set("klingon"), GE_NOTFOUND);
    CHECK_EQ(scr_charset, CH_AUTO);
    tt_close();
}

int main(int argc, char **argv)
{
    os_init(argc, argv);
    CHECK_EQ(mem_init(100000UL, 60000UL, 0), GE_OK);
    GT_RUN(test_utf8);
    GT_RUN(test_latin1);
    GT_RUN(test_ascii);
    GT_RUN(test_signs);
    GT_RUN(test_marked_text);
    GT_RUN(test_dec);
    GT_RUN(test_ask);
    GT_RUN(test_setting);
    CHECK_EQ(mem_used(), 0);
    mem_shutdown();
    os_shutdown();
    return GT_END();
}
