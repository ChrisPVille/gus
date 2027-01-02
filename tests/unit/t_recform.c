/* t_recform.c -- forms made from a schema with every type of field, and CSV
 * files: quoting, foreign columns, damaged input. */
#include "t_rec.h"
#include "tui_dt.h"
#include "gusapp.h"
#include "gusedit.h"

const GusModule *const gus_modules[1];

static Doc *doc;
static RecDraft *draft;

static const char *got(int f)
{
    static char buf[200];

    rec_draft_get(draft, f, buf, sizeof buf);
    return buf;
}

static void begin(const char *text)
{
    CHECK_EQ(doc_open(&doc, &tr_type, NULL, DOC_CREATE, NULL), GE_OK);
    CHECK_EQ(rec_draft_new(&draft, rec_of(doc), REC_NONE), GE_OK);
    if (text != NULL)
        CHECK_EQ(rec_draft_set(draft, F_NAME, text), GE_OK);
    CHECK(tk_open_mem(80, 25));
}

static void end(void)
{
    rec_draft_free(draft);
    doc_discard(doc);
    tk_close();
}

static int refused;

static int check(void *ctx, RecDraft *r)
{
    CHECK(ctx == &refused);
    CHECK(r == draft);
    return refused++ > 0;
}

static void gold(void)
{
    dt_gold("rec_form");
}

static int run(void)
{
    RecForm f;

    memset(&f, 0, sizeof f);
    f.title = "Toy";
    f.ctx = &refused;
    f.check = check;
    refused = 0;
    return rec_form_run(&f, draft);
}

#define KEY(k) { k, NULL, 0 }
#define TAB KEY(SK_TAB)
#define ENTER KEY(SK_ENTER)

static void birthday(void)
{
    CHECK(dt_find("Born: enter a date such as 2026-12-29") > 0);
}

/* What is typed after a message replaces what was wrong, and a date may be
 * written in words. */
static void test_again(void)
{
    static const Step s[] = {
        TAB, TAB, TAB, KEY('1'), KEY('2'), KEY(' '), KEY('M'), ENTER,
        { 0, NULL, birthday }, ENTER,
        { 0, NULL, NULL }, KEY('1'), KEY('2'), KEY(' '), KEY('M'), KEY('a'), KEY('r'),
        KEY('c'), KEY('h'), KEY(' '), KEY('1'), KEY('9'), KEY('8'), KEY('0'),
        ENTER, ENTER
    };

    begin(NULL);
    SCRIPT(s);
    CHECK_EQ(run(), IDOK);
    CHECK_STR(got(F_BORN), "1980-03-12");
    end();
}

/* Name, given, size, born, kind, tags, good, when, notes. */
static void test_types(void)
{
    static const Step s[] = {
        KEY('a'), TAB, KEY('b'), TAB,
        KEY('x'), ENTER, ENTER,         /* no number: a message */
        KEY(SK_HOME), KEY(SK_DEL), KEY('4'), KEY('2'), TAB,
        KEY('2'), KEY('0'), KEY('2'), KEY('4'), KEY('-'), KEY('2'), KEY('-'),
        KEY('3'), KEY('0'), ENTER, ENTER,       /* no such day */
        KEY(SK_END), KEY(SK_BKSP), KEY(SK_BKSP), KEY('2'), KEY('9'), TAB,
        KEY('h'), TAB,
        KEY('q'), KEY(','), KEY(' '), KEY('p'), TAB,
        KEY(' '), TAB,
        { 0, NULL, gold },
        ENTER,                          /* check() refuses */
        ENTER
    };

    begin(NULL);
    SCRIPT(s);
    CHECK_EQ(run(), IDOK);
    CHECK_EQ(tk_left, 0);
    CHECK_EQ(refused, 2);
    CHECK_STR(got(F_NAME), "a");
    CHECK_STR(got(F_GIVEN), "b");
    CHECK_STR(got(F_SIZE), "42");
    CHECK_STR(got(F_BORN), "2024-02-29");
    CHECK_STR(got(F_KIND), "high");
    CHECK(gus_strstr(got(F_CAT), "q", 0) != NULL);
    CHECK_STR(got(F_OK), "1");
    CHECK_STR(got(F_AT), "");
    end();
}

/* What was not touched stays, also a value a field cannot show whole or one
 * of a later version; Esc changes nothing. */
static void test_untouched(void)
{
    static const Step ok[] = { ENTER, ENTER };
    static const Step esc[] = { KEY('z'), KEY(SK_ESC) };
    static char text[601];

    memset(text, 'n', 600);
    text[300] = '\n';
    begin("first");
    CHECK_EQ(rec_draft_set(draft, F_GIVEN, text), GE_OK);
    CHECK_EQ(rec_draft_put(draft, F_KIND, (const u8 *)"extreme", 7), GE_OK);
    SCRIPT(ok);
    CHECK_EQ(run(), IDOK);
    CHECK_EQ(rec_draft_get(draft, F_GIVEN, NULL, 0), 600);
    CHECK_STR(got(F_KIND), "extreme");
    SCRIPT(esc);
    CHECK_EQ(run(), IDCANCEL);
    CHECK_STR(got(F_NAME), "first");
    end();
}

static void close_it(void)
{
    tui_cmd(CMD_WINDOW_CLOSE, NULL);
}

static int of_dialog;           /* what the last line said */

static void look(void)
{
    char row[81];
    int x;

    tui_update();
    for (x = 0; x < 80; x++)
        row[x] = (char)scr_cell(x, 24)->ch;
    row[80] = 0;
    of_dialog = strstr(row, "Cancel") != NULL;
    CHECK(strstr(row, "Close") != NULL);
}

static void type_tag(void) { tui_no_char(0x141); }

static void test_memo(void)
{
    static const Step keep[] = {
        KEY(SK_END), KEY('!'), KEY(SK_ENTER), KEY('+'), KEY(SK_CTRL | 'S')
    };
    static const Step drop[] = {
        KEY('?'), { 0, NULL, close_it }, KEY(SK_ALT | 'n')
    };
    static char text[REC_TEXT_MAX + 1];
    u16 i;

    begin(NULL);
    gus_strlcpy(text, "one\n\ntwo", sizeof text);
    SCRIPT(keep);
    CHECK_EQ(rec_memo_edit("Notes", text, sizeof text), IDOK);
    CHECK_EQ(tk_left, 0);
    CHECK_STR(text, "one!\n+\n\ntwo");
    SCRIPT(drop);
    CHECK_EQ(rec_memo_edit("Notes", text, sizeof text), IDCANCEL);
    CHECK_EQ(tk_left, 0);
    CHECK_STR(text, "one!\n+\n\ntwo");
    {
        static const Step tag[] = {
            { 0, NULL, type_tag }, { 0, NULL, type_tag }, KEY(SK_BKSP),
            KEY(SK_CTRL | 'S')
        };
        char some[40] = "ab";

        SCRIPT(tag);
        CHECK_EQ(rec_memo_edit("Notes", some, sizeof some), IDOK);
        CHECK_EQ(tk_left, 0);
        CHECK(strcmp(some, "{u+0141}ab") == 0 || strcmp(some, "ab{u+0141}") == 0);
    }
    /* Opened from a dialog it has its own keys on the last line: Enter is not OK. */
    {
        static const Step see[] = { { 0, NULL, look }, KEY(SK_CTRL | 'S') };

        (void)tui_status_dialogs(1);
        SCRIPT(see);
        CHECK_EQ(rec_memo_edit("Notes", text, sizeof text), IDOK);
        CHECK_EQ(of_dialog, 0);
        CHECK_EQ(tui_status_dialogs(0), 1);
    }
    /* The longest there is, with a line longer than a block of text. */
    for (i = 0; i < REC_TEXT_MAX; i++)
        text[i] = (char)(i == 3000 ? '\n' : 'a' + i % 26);
    text[REC_TEXT_MAX] = 0;
    {
        static const Step save[] = { KEY(SK_CTRL | 'S') };

        SCRIPT(save);
        CHECK_EQ(rec_memo_edit("Notes", text, sizeof text), IDOK);
    }
    CHECK_EQ(strlen(text), REC_TEXT_MAX);
    CHECK(text[2999] == 'a' + 2999 % 26 && text[3000] == '\n');
    end();
}

/* ---- CSV ---- */

static int csv(const char *text, u16 *added, u16 *unknown)
{
    IoRd r;

    io_rd_mem(&r, (const u8 *)text, (u16)strlen(text));
    return rec_csv_read(doc, &r, added, unknown, NULL, NULL);
}

static void test_csv(void)
{
    u16 added, unknown;
    RecView *v;
    IoWr w;

    begin(NULL);
    CHECK_EQ(csv("\xEF\xBB\xBF" "Name,SIZE,Shoe,notes,kind\r\n"
                 "\"O\"\"Hara, S\",7,9,\"a\r\nb\",LOW\r\n"
                 "\r\n"
                 "Short\r\n"
                 "Bad,many,,,\r\n"
                 "Last,3,,x,normal,more,and,more", &added, &unknown), GE_OK);
    CHECK_EQ(added, 4);
    CHECK_EQ(unknown, 1);
    CHECK_STR(tr_field(rec_of(doc), 1, F_NAME), "O\"Hara, S");
    CHECK_STR(tr_field(rec_of(doc), 1, F_NOTE), "a\nb");
    CHECK_STR(tr_field(rec_of(doc), 1, F_KIND), "low");
    CHECK_STR(tr_field(rec_of(doc), 2, F_NAME), "Short");
    CHECK_STR(tr_field(rec_of(doc), 3, F_SIZE), "");
    CHECK_STR(tr_field(rec_of(doc), 4, F_NOTE), "x");
    CHECK_EQ(rec_view_new(&v, rec_of(doc), NULL), GE_OK);
    io_wr_mem(&w, (u8 *)tr_out, sizeof tr_out - 1);
    CHECK_EQ(rec_csv_write(v, &w, 0), GE_OK);
    tr_out[w.len] = 0;
    CHECK_STR(tr_out,
              "name,given,size,born,kind,cat,ok,at,note\n"
              "Bad,,,,,,,,\n"
              "Last,,3,,normal,,,,x\n"
              "\"O\"\"Hara, S\",,7,,low,,,,\"a\nb\"\n"
              "Short,,,,,,,,\n");
    rec_view_free(v);
    CHECK_EQ(doc_undo(doc), GE_OK);
    CHECK_EQ(rec_count(rec_of(doc)), 0);
    /* Names nothing, or nothing at all; a quote that never ends. */
    CHECK_EQ(csv("a,b\n1,2\n", &added, &unknown), GE_FORMAT);
    CHECK_EQ(csv("", &added, &unknown), GE_FORMAT);
    CHECK_EQ(csv("name\n\"open\nand on", &added, &unknown), GE_OK);
    CHECK_EQ(added, 1);
    end();
}

int main(int argc, char **argv)
{
    dt_main(argc, argv);
    GT_RUN(test_types);
    GT_RUN(test_again);
    GT_RUN(test_untouched);
    GT_RUN(test_memo);
    GT_RUN(test_csv);
    tk_end();
    return GT_END();
}
