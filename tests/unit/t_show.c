/* t_show.c -- Show: decks and their slides, editing in the outline, undo,
 * recovery, the other views, import, export and templates. */
#include "gus.h"
#include "gtest.h"
#include "t_show.h"
#include "t_noted.h"
#include "contrast.h"

static const Step no[] = { { 'n', 0, 0 } };
static const Step enter[] = { { SK_ENTER, 0, 0 } };

/* ---- the list of slides ---- */

/* For two clicks that are a double click however slow the machine is. */
static u32 one_moment(void)
{
    return 1000;
}

static TxDoc *read_deck(const char *text)
{
    static char buf[1500];
    TxDoc *tx = NULL;
    IoRd r;

    gus_strlcpy(buf, text, sizeof buf);
    io_rd_mem(&r, (const u8 *)buf, (u16)strlen(buf));
    CHECK_EQ(sh_read_deck(&tx, &r), GE_OK);
    return tx;
}

/* Titles and layouts, "2:Sales are up ". */
static const char *list(ShDeck *k)
{
    static char buf[2000];
    char title[60];
    ShSlide s;
    u16 i, n = 0;

    buf[0] = 0;
    for (i = 0; i < sh_count(k); i++) {
        sh_slide(k, i, &s);
        CHECK_EQ(sh_slide_at(k, s.from), i);
        CHECK_EQ(sh_slide_at(k, s.to - 1), i);
        (void)sh_title(k, &s, title, sizeof title);
        n = (u16)(n + gus_fmt(buf + n, (u16)(sizeof buf - n), "%u:%s ",
                              (unsigned)s.layout, title));
    }
    return buf;
}

static void test_list(void)
{
    TxDoc *tx = read_deck(st_deck);
    ShDeck k;
    ShSlide s;

    sh_deck_init(&k, tx);
    CHECK_EQ(sh_deck_slice(&k, 3), 1);
    CHECK_STR(list(&k), "1:Pumps for all 0:Sales are up 2:For and against "
              "3:Figures 5:What they say 6:Code ");
    CHECK_EQ(sh_deck_slice(&k, 3), 0);
    sh_slide(&k, 99, &s);
    CHECK_EQ(s.no, 5);
    CHECK_EQ(s.to, tx_len(tx->text));
    sh_deck_free(&k);
    tx_doc_free(tx);

    /* Text before the first title, unknown layouts, headings. */
    tx = read_deck("%gus show 1\n@p loose\n@slide-photo Beach\n@h1 Next\n"
                   "@h2 item\n");
    sh_deck_init(&k, tx);
    CHECK_STR(list(&k), "0: 0:Beach 0:Next ");
    sh_slide(&k, 0, &s);
    CHECK(!s.titled && s.from == 0 && s.body == 0 && s.to == 6);
    sh_deck_free(&k);
    tx_doc_free(tx);

    tx = read_deck("%gus show 1\n");
    sh_deck_init(&k, tx);
    CHECK_EQ(sh_count(&k), 1);
    sh_deck_free(&k);
    tx_doc_free(tx);
    CHECK_EQ(mem_used(), 0);
}

/* Random changes: the list must be that of a new look at the text. */
static void test_follow(void)
{
    static u8 op[64];
    static char was[2000];
    static u32 seed = 7;
    TxDoc *tx = read_deck(st_deck);
    ShDeck k, fresh;
    u32 at, len;
    u16 n, style;
    int i;

    sh_deck_init(&k, tx);
    for (i = 0; i < 400; i++) {
        seed = seed * 1103515245UL + 12345;
        len = tx_len(tx->text);
        at = (seed >> 8) % (len - 1);
        style = (u16)tx_style_id(tx, sh_layout_style((int)(seed >> 5) & 3),
                                 0);
        switch ((seed >> 28) % 5) {
        case 0:
            n = tx_op_insert(op, sizeof op, at, (const u8 *)"\n", 1, style);
            break;
        case 1:
            n = tx_op_delete(op, sizeof op, at,
                             GUS_MIN((seed >> 20) % 9 + 1, len - 1 - at));
            break;
        case 2:
            at = tx_para_end(tx->text, at);
            n = tx_op_pattr(op, sizeof op, at, 1, TXP_STYLE,
                            (u16)((seed & 64) ? style : TXS_LI));
            break;
        default:
            n = tx_op_insert(op, sizeof op, at, (const u8 *)"wxyz", 4, 0);
        }
        CHECK_EQ(tx_op_apply(tx, op, n), GE_OK);
        sh_deck_op(&k, op, n);
        if (seed & 128)
            continue;           /* several before anyone looks */
        if (seed & 256)
            (void)sh_deck_slice(&k, 2);
        gus_strlcpy(was, list(&k), sizeof was);
        sh_deck_init(&fresh, tx);
        CHECK_STR(was, list(&fresh));
        sh_deck_free(&fresh);
    }
    sh_deck_free(&k);
    tx_doc_free(tx);
}

/* ---- the outline ---- */

static void test_outline(void)
{
    st_open_mem();
    CHECK_EQ(app_new("show"), GE_OK);
    wt_drain();
    CHECK_STR(st_styles(), "slide-title ");
    /* Nothing in it yet: how to begin, in place of the fields (UX2-079). */
    CHECK_STR(tk_row(24), " Type the title, Enter for bullets  F1 Help  F6 Slide"
              "  F9 List    INS");
    wt_type("P");
    st_rest();
    CHECK(strstr(tk_row(24), "F1 Help  F6 Slide") == tk_row(24) + 1);
    CHECK(dt_sees("Slide 1/1"));
    tk_type(SK_BKSP);
    st_rest();
    CHECK(dt_sees("Type the title"));
    /* Enter: from the title to the text, from an empty item to a slide. */
    wt_type("Pumps\nfor all");
    CHECK_STR(st_styles(), "slide-title p ");
    CHECK_EQ(wt_cmd(CMD_SHOW_NEW, NULL), GE_OK);
    wt_type("Sales\none\ntwo");
    CHECK_STR(st_styles(), "slide-title p slide li li ");
    CHECK_EQ(wt_cmd(CMD_EDIT_TAB, NULL), GE_OK);
    wt_type("\nthree\n");
    CHECK_STR(st_styles(), "slide-title p slide li li2 li2 li2 ");
    wt_type("\n");
    CHECK_STR(st_styles(), "slide-title p slide li li2 li2 li ");
    wt_type("\nNext\nfour");
    CHECK_STR(st_styles(), "slide-title p slide li li2 li2 slide li ");
    CHECK_STR(wt_text(), "Pumps/for all/Sales/one/two/three/Next/four");
    /* Levels: an item out of the first one is a slide, and back. */
    CHECK_EQ(wt_cmd(CMD_PARA_PROMOTE, NULL), GE_OK);
    CHECK_STR(st_styles(), "slide-title p slide li li2 li2 slide slide ");
    CHECK_EQ(wt_cmd(CMD_EDIT_TAB, NULL), GE_OK);
    CHECK_STR(st_styles(), "slide-title p slide li li2 li2 slide li ");
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK_STR(st_styles(), "slide-title p slide li li2 li2 slide slide ");
    /* Enter within a title makes two slides of one. */
    st_at("les");
    wt_type("\n");
    CHECK_STR(wt_text(), "Pumps/for all/Sa/les/one/two/three/Next/four");
    CHECK_STR(st_styles(),
              "slide-title p slide slide li li2 li2 slide slide ");
    ASKING(no, wt_cmd(CMD_WINDOW_CLOSE, NULL));
    wt_close();
}

/* Undoes everything the last command did, checks that it was one step. */
static void one_step(const char *was)
{
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK_STR(wt_text(), was);
    CHECK_EQ(wt_cmd(CMD_EDIT_REDO, NULL), GE_OK);
}

/* In the list, too, the highlight is on the slide that undo brings back. */
static void test_back(void)
{
    u16 i;

    st_open_mem();
    st_open("bk.gs", "%gus show 1\n@slide A\n@li a1\n@slide B\n@li b1\n"
            "@slide C\n@li c1\n@slide D\n@li d1\n");
    CHECK_EQ(wt_cmd(CMD_SHOW_LIST, NULL), GE_OK);
    for (i = 0; i < 4; i++) {
        sh_go(st_win(), i);
        CHECK_EQ(wt_cmd(CMD_EDIT_DELETE, NULL), GE_OK);
        CHECK_EQ(sh_count(sh_deck(st_win())), 3);
        sh_go(st_win(), (u16)(i < 2 ? 2 : 0));
        CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
        CHECK_STR(wt_text(), "A/a1/B/b1/C/c1/D/d1");
        CHECK_EQ(sh_current(st_win()), i);
    }
    /* A slide that changed. */
    CHECK_EQ(wt_cmd(CMD_SHOW_OUTLINE, NULL), GE_OK);
    st_at("c1");
    wt_type("x");
    CHECK_EQ(wt_cmd(CMD_SHOW_LIST, NULL), GE_OK);
    sh_go(st_win(), 0);
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK_EQ(sh_current(st_win()), 2);
    wt_close();
}

static void test_slides(void)
{
    static char was[300], styles[200];
    static const char deck[] = "%gus show 1\n@slide A\n@li a1\n@li a2\n"
                               "@slide-two B\n@li2 b1\n@note bn\n@slide C\n"
                               "@li:kn c1\n";

    st_open_mem();
    st_open("s.gs", deck);
    gus_strlcpy(was, wt_text(), sizeof was);
    st_at("b1");
    CHECK_EQ(sh_current(st_win()), 1);
    CHECK_EQ(wt_cmd(CMD_SHOW_UP, NULL), GE_OK);
    CHECK_STR(wt_text(), "B/b1/bn/A/a1/a2/C/c1");
    CHECK_STR(st_styles(), "slide-two li2 note slide li li slide li ");
    CHECK_EQ(sh_current(st_win()), 0);
    one_step(was);
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    /* The last one: the final mark of the text changes hands. */
    st_at("b1");
    gus_strlcpy(styles, st_styles(), sizeof styles);
    CHECK_EQ(wt_cmd(CMD_SHOW_DOWN, NULL), GE_OK);
    CHECK_STR(wt_text(), "A/a1/a2/C/c1/B/b1/bn");
    CHECK_STR(st_styles(), "slide li li slide li slide-two li2 note ");
    CHECK_EQ(sh_current(st_win()), 2);
    one_step(was);
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK_STR(st_styles(), styles);

    st_at("c1");
    CHECK_EQ(wt_cmd(CMD_SHOW_DOWN, NULL), GE_RANGE);
    CHECK_EQ(wt_cmd(CMD_SHOW_DUPLICATE, NULL), GE_OK);
    CHECK_STR(wt_text(), "A/a1/a2/B/b1/bn/C/c1/C/c1");
    one_step(was);
    CHECK_EQ(wt_cmd(CMD_SHOW_DELETE, NULL), GE_OK);
    CHECK_STR(wt_text(), was);
    CHECK_EQ(wt_cmd(CMD_SHOW_DELETE, NULL), GE_OK);
    CHECK_STR(wt_text(), "A/a1/a2/B/b1/bn");
    CHECK_STR(st_styles(), "slide li li slide-two li2 note ");
    one_step(was);
    st_at("a1");
    CHECK_EQ(wt_cmd(CMD_SHOW_DELETE, NULL), GE_OK);
    CHECK_STR(wt_text(), "B/b1/bn");
    CHECK_EQ(wt_cmd(CMD_SHOW_DELETE, NULL), GE_OK);
    CHECK_STR(wt_text(), "");
    CHECK_STR(st_styles(), "slide-title ");

    /* Layouts and notes. */
    CHECK_EQ(wt_cmd(CMD_SHOW_LAYOUT, "table"), GE_OK);
    CHECK_STR(st_styles(), "slide-table ");
    CHECK_EQ(wt_cmd(CMD_SHOW_LAYOUT, "slide-code"), GE_OK);
    CHECK_STR(st_styles(), "slide-code ");
    CHECK_EQ(wt_cmd(CMD_SHOW_LAYOUT, "nice"), GE_NOTFOUND);
    ASKING(enter, wt_cmd(CMD_SHOW_LAYOUT, NULL));
    CHECK_EQ(wt_cmd(CMD_SHOW_NOTES, NULL), GE_OK);
    wt_type("say it");
    CHECK_STR(wt_text(), "/say it");
    CHECK_STR(st_styles(), "slide-code note ");
    CHECK_EQ(wt_cmd(CMD_SHOW_NOTES, NULL), GE_OK);
    CHECK_STR(st_styles(), "slide-code note ");
    ASKING(no, wt_cmd(CMD_WINDOW_CLOSE, NULL));
    wt_close();
}

/* A layout chosen when the slide has its text already. */
static void test_convert(void)
{
    st_open_mem();
    st_open("c.gs", "%gus show 1\n@slide A\n@li a1\n@li2 a2\n@li a3\n");
    CHECK_EQ(wt_cmd(CMD_SHOW_LAYOUT, "code"), GE_OK);
    CHECK_STR(st_styles(), "slide-code code li2 code ");
    CHECK_EQ(wt_cmd(CMD_SHOW_LAYOUT, "table"), GE_OK);
    CHECK_STR(st_styles(), "slide-table th li2 tr ");
    CHECK_EQ(wt_cmd(CMD_SHOW_LAYOUT, "slide"), GE_OK);
    CHECK_STR(st_styles(), "slide li li2 li ");
    CHECK_EQ(wt_cmd(CMD_SHOW_LAYOUT, "chart"), GE_OK);
    CHECK_STR(st_styles(), "slide-chart li li2 li ");
    CHECK(dt_sees("Slides menu puts the chart"));
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);       /* in one step each */
    CHECK_STR(st_styles(), "slide-table th li2 tr ");
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK_STR(st_styles(), "slide li li2 li ");

    /* A title, Enter, and only then the layout. */
    CHECK_EQ(wt_cmd(CMD_SHOW_NEW, NULL), GE_OK);
    wt_type("Sales\n");
    CHECK_EQ(wt_cmd(CMD_SHOW_LAYOUT, "chart"), GE_OK);
    CHECK_STR(st_styles(), "slide li li2 li slide-chart object ");
    wt_type("chart kind=bar v1=1;2");
    CHECK_EQ(wt_cmd(CMD_SHOW_LAYOUT, "slide"), GE_OK);
    CHECK_STR(st_styles(), "slide li li2 li slide object ");
    /* The words before the layout. */
    CHECK_EQ(wt_cmd(CMD_SHOW_NEW, NULL), GE_OK);
    wt_type("Costs\nchart kind=bar v1=1;2");
    CHECK_STR(st_styles(), "slide li li2 li slide object slide li ");
    CHECK_EQ(wt_cmd(CMD_SHOW_LAYOUT, "chart"), GE_OK);
    CHECK_STR(st_styles(), "slide li li2 li slide object slide-chart object ");
    ASKING(no, wt_cmd(CMD_WINDOW_CLOSE, NULL));
    wt_close();
}

static u32 text_sum(const TxStore *t)
{
    u32 pos, sum = 0;

    for (pos = 0; pos < tx_len(t); pos++)
        sum = sum * 31 + (u8)tx_char(t, pos) + tx_attr(t, pos);
    return sum;
}

/* A slide longer than the pieces it is copied in, moved away and back. */
static void test_long(void)
{
    WrDoc *d;
    u32 len, sum;

    st_open_mem();
    st_open("l.gs", "%gus show 1\n@slide A\n@li a\n@slide B\n@li b\n");
    d = wt_win()->d;
    wt_fill(d, 40);
    st_at("Paragraph 7 ");
    CHECK_EQ(wt_cmd(CMD_EDIT_TAB, NULL), GE_OK);
    len = tx_len(d->tx->text);
    sum = text_sum(d->tx->text);
    CHECK_EQ(wt_cmd(CMD_SHOW_UP, NULL), GE_OK);
    CHECK_EQ(tx_len(d->tx->text), len);
    CHECK_EQ(tx_char(d->tx->text, 0), 'B');
    CHECK_EQ(tx_char(d->tx->text, len - 4), 'A');
    CHECK_EQ(sh_count(sh_deck(st_win())), 2);
    CHECK(text_sum(d->tx->text) != sum);
    CHECK_EQ(wt_cmd(CMD_SHOW_DOWN, NULL), GE_OK);
    CHECK_EQ(text_sum(d->tx->text), sum);
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK_EQ(text_sum(d->tx->text), sum);
    ASKING(no, wt_cmd(CMD_WINDOW_CLOSE, NULL));
    wt_close();
}

/* The comment with this number is on `text`. */
static int note_on(int i, const char *text)
{
    TxComment c;
    char buf[40];
    const TxDoc *tx = wt_win()->d->tx;

    if (tx_cmt_get(tx, i, &c) != GE_OK || c.to - c.from >= sizeof buf)
        return 0;
    buf[tx_read(tx->text, c.from, (u8 *)buf, (u16)(c.to - c.from))] = 0;
    return strcmp(buf, text) == 0;
}

/* Comments go with the slide that is moved, and stay on the other one. */
static void test_move_notes(void)
{
    static u8 buf[100];
    static const char *const on[] = { "a1", "bee", "sea" };
    static char was[200];
    TxComment c;
    Doc *doc;
    int i, k;

    st_open_mem();
    st_open("m.gs", "%gus show 1\n@slide A\n@li a1 and more of it\n"
            "@slide B\n@li bee\n@slide C\n@li sea\n");
    doc = wt_win()->d->doc;
    memset(&c, 0, sizeof c);
    c.author = "Ann";
    c.text = "look";
    for (i = 0; i < 3; i++) {
        st_at(on[i]);
        c.id = (u16)(i + 1);
        c.from = ed_pos(wt_win()->v);
        c.to = c.from + (u32)strlen(on[i]);
        CHECK_EQ(doc_apply(doc, buf, tx_op_cmt(buf, sizeof buf, &c), 0),
                 GE_OK);
    }
    gus_strlcpy(was, wt_text(), sizeof was);
    /* Every slide past every other one, there and back. */
    for (k = 0; k < 3; k++) {
        st_at(on[k]);
        for (i = 0; i < 2; i++)
            (void)wt_cmd(CMD_SHOW_DOWN, NULL);
        for (i = 0; i < 3; i++)
            CHECK(note_on(i, on[i]));
        for (i = 0; i < 2; i++)
            (void)wt_cmd(CMD_SHOW_UP, NULL);
        for (i = 0; i < 3; i++)
            CHECK(note_on(i, on[i]));
    }
    st_at(sh_slide_at(sh_deck(st_win()), 0) == 0 &&
          wt_text()[0] == 'A' ? "sea" : "a1");
    gus_strlcpy(was, wt_text(), sizeof was);
    CHECK_EQ(wt_cmd(CMD_SHOW_UP, NULL), GE_OK);
    CHECK(strcmp(wt_text(), was) != 0);
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK_STR(wt_text(), was);
    for (i = 0; i < 3; i++)
        CHECK(note_on(i, on[i]));
    ASKING(no, wt_cmd(CMD_WINDOW_CLOSE, NULL));
    wt_close();
}

/* Saving ends after the file has been written in idle time; whoever reads the
 * deck before that gets the new text. */
static void test_save(void)
{
    TxDoc *tx = NULL;
    void *model = NULL;
    Doc *doc;
    u16 i;

    st_open_mem();
    st_open("w.gs", st_deck);
    doc = wt_win()->d->doc;
    st_at("Sales");
    wt_type("New ");
    CHECK_EQ(wt_cmd(CMD_FILE_SAVE, NULL), GE_OK);
    CHECK_EQ(doc_saving(doc), 1);
    /* The emulator of the DOS tests does nothing for "commit file", but
     * writing no bytes brings out what was written. */
    if (os_names_83() && doc->j.f >= 0)
        CHECK_EQ(os_truncate(doc->j.f, doc->j.size), GE_OK);
    CHECK_EQ(doc_read(&model, &sh_doctype, "w.gs"), GE_OK);
    tx = (TxDoc *)model;
    CHECK(tx != NULL && gus_strstr(wt_text(), "New Sales", 0) != NULL);
    if (tx != NULL) {
        CHECK_EQ(tx_len(tx->text), tx_len(wt_win()->d->tx->text));
        CHECK_EQ(text_sum(tx->text), text_sum(wt_win()->d->tx->text));
        tx_doc_free(tx);
    }
    /* The file is written when nobody has typed for a while. */
    for (i = 1; i < 50 && doc_saving(doc); i++) {
        doc_tick(doc, os_ticks() + 1000UL * i);
        wt_drain();
    }
    CHECK_EQ(doc_saving(doc), 0);
    CHECK_EQ(doc_save_error(doc), GE_OK);
    CHECK_EQ(doc_modified(doc), 0);
    CHECK_EQ(wt_cmd(CMD_WINDOW_CLOSE, NULL), GE_OK);
    CHECK_EQ(app_open("w.gs"), GE_OK);
    CHECK(gus_strstr(wt_text(), "New Sales", 0) != NULL);
    CHECK_EQ(wt_cmd(CMD_WINDOW_CLOSE, NULL), GE_OK);
    wt_close();
}

/* ---- files ---- */

static void test_files(void)
{
    static const Step yes[] = { { 'y', 0, 0 } };
    static char all[1500];
    char buf[80];

    st_open_mem();
    st_open("t.gs", st_deck);
    CHECK_EQ(wt_cmd(CMD_FILE_SAVEAS, "u.gs"), GE_OK);
    gus_strlcpy(all, wt_read("u.gs"), sizeof all);
    CHECK(strncmp(all, "%gus show 1\n%title Pumps\n%rev ", 30) == 0);
    CHECK_STR(gus_strstr(all, "@slide-title", 0),
              gus_strstr(st_deck, "@slide-title", 0));
    /* A template is a deck of another name; not a file of Write. */
    CHECK_EQ(wt_cmd(CMD_FILE_SAVEAS, "u.gt"), GE_OK);
    ASKING(enter, CHECK(wt_cmd(CMD_FILE_SAVEAS, "u.gw") != GE_OK));
    CHECK_EQ(wt_cmd(CMD_SHOW_TEMPLATE, "u.gt"), GE_OK);
    CHECK_EQ(tui_win_count(), 2);
    CHECK(wt_win()->d->number != 0);
    CHECK_STR(tx_prop_get(wt_win()->d->tx, "title"), "Pumps");
    ASKING(no, wt_cmd(CMD_WINDOW_CLOSE, NULL));
    ASKING(no, CHECK_EQ(app_open("none.gs"), GE_CANCEL));
    ASKING(yes, CHECK_EQ(app_open("fresh.gs"), GE_OK));
    wt_write("write.gs", "%gus write 1\n@p x\n");
    ASKING(enter, CHECK(app_open("write.gs") != GE_OK));
    CHECK_EQ(show_module.describe("t.gs", buf, sizeof buf), GE_OK);
    CHECK_STR(buf, "Presentation, 509 bytes, \"Pumps\"");
    wt_close();
}

static void test_never_saved(void)
{
    st_open_mem();
    CHECK_EQ(app_new("show"), GE_OK);
    wt_drain();
    wt_type("Pumps\nfor all");
    wt_lost();
    CHECK_STR(wt_text(), "Pumps/for all");
    CHECK_STR(st_styles(), "slide-title p ");
    ASKING(no, wt_cmd(CMD_WINDOW_CLOSE, NULL));
    ASKING(no, wt_cmd(CMD_WINDOW_CLOSE, NULL));
    CHECK_EQ(doc_unsaved_list(NULL, 0), 0);
    wt_close();
}

/* What was typed and moved before the machine stopped comes back. */
static void test_recovered(void)
{
    static const char deck[] = "%gus show 1\n@slide A\n@li a\n@slide B\n"
                               "@li b\n";
    static char text[200], styles[200];

    st_open_mem();
    st_open("r.gs", deck);
    st_at("b");
    wt_type("new ");
    CHECK_EQ(wt_cmd(CMD_SHOW_UP, NULL), GE_OK);
    CHECK_EQ(wt_cmd(CMD_SHOW_LAYOUT, "quote"), GE_OK);
    CHECK_EQ(wt_cmd(CMD_SHOW_NOTES, NULL), GE_OK);
    wt_type("note");
    gus_strlcpy(text, wt_text(), sizeof text);
    gus_strlcpy(styles, st_styles(), sizeof styles);
    CHECK_STR(text, "B/new b/note/A/a");
    wt_crash_copy("r.gs", "r2.gs");
    ASKING(no, wt_cmd(CMD_WINDOW_CLOSE, NULL));
    ASKING(enter, CHECK_EQ(app_open("r2.gs"), GE_OK));
    CHECK_STR(wt_text(), text);
    CHECK_STR(st_styles(), styles);
    CHECK_STR(st_styles(), "slide-quote quote note slide li ");
    ASKING(no, wt_cmd(CMD_WINDOW_CLOSE, NULL));
    wt_close();
}

/* ---- views ---- */

static void test_views(void)
{
    ShWin *w;

    st_open_mem();
    st_open("v.gs", st_deck);
    w = st_win();
    CHECK(tk_shows(24, "Slide 1/6     Title"));
    CHECK(dt_sees("# Sales are up"));
    CHECK(dt_sees("Note: Mention the customer."));
    st_at("pumps");
    CHECK_EQ(wt_cmd(CMD_NOTES_OTHER, NULL), GE_OK);
    CHECK_EQ(w->view, SV_SLIDE);
    CHECK(tk_shows(24, "Slide 2/6     Bullets"));
    CHECK(dt_sees("Revenue grew by 12 per cent"));
    CHECK(!dt_sees("Mention"));
    /* Keys that move the cursor move to other slides. */
    tk_type(SK_PGDN);
    wt_drain();
    CHECK_EQ(w->sel, 2);
    CHECK(dt_sees("loud"));
    tk_type(SK_END | SK_CTRL);
    wt_drain();
    CHECK_EQ(w->sel, 5);
    tk_type(SK_UP);
    tk_type(SK_UP);
    wt_drain();
    CHECK(dt_sees("3400"));
    tk_type('x');               /* there is no text to type in */
    wt_drain();
    CHECK(!doc_modified(w->w.d->doc));
    tk_type(SK_ENTER);
    wt_drain();
    CHECK_EQ(w->view, SV_OUTLINE);
    CHECK_EQ(sh_current(w), 3);

    CHECK_EQ(wt_cmd(CMD_NOTES_OUTLINE, NULL), GE_OK);
    CHECK_EQ(w->view, SV_LIST);
    CHECK(tk_shows(4, "2  Sales are up"));
    CHECK(dt_sees("3400"));
    tk_type(SK_DOWN);
    wt_drain();
    CHECK(dt_sees("Best pump ever."));
    CHECK_EQ(wt_cmd(CMD_SHOW_UP, NULL), GE_OK);
    CHECK_EQ(w->sel, 3);
    CHECK(tk_shows(6, "4  What they say"));
    CHECK(tk_shows(7, "5  Figures"));
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK(tk_shows(6, "4  Figures"));
    tk_type(SK_DEL);
    wt_drain();
    CHECK_EQ(sh_count(sh_deck(w)), 5);
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK_EQ(wt_cmd_num(CMD_EDIT_GOTO, 2), GE_OK);
    CHECK_EQ(w->sel, 1);
    CHECK_EQ(wt_cmd_num(CMD_EDIT_GOTO, 7), GE_RANGE);
    /* A click selects, a double click opens (OWN-03). */
    dt_click("2  Sales are up");
    CHECK_EQ(w->view, SV_LIST);
    tui_press_clock = one_moment;
    dt_click("4  Figures");
    CHECK(w->view == SV_LIST && w->sel == 3);
    dt_click("4  Figures");
    tui_press_clock = os_ticks;
    CHECK_EQ(w->view, SV_OUTLINE);
    CHECK_EQ(wt_cmd(CMD_NOTES_OUTLINE, NULL), GE_OK);
    /* What needs the text goes there. */
    CHECK_EQ(wt_cmd(CMD_EDIT_FIND, "customer"), GE_OK);
    CHECK_EQ(w->view, SV_OUTLINE);
    CHECK_STR(wt_sel(), "customer");

    /* Two windows: the slide follows the typing after a pause. */
    CHECK_EQ(wt_cmd(CMD_VIEW_NEWWINDOW, NULL), GE_OK);
    CHECK(strstr(tui_stat_msg, "New view of ") == tui_stat_msg);
    CHECK_EQ(tui_win_count(), 2);
    sh_view(w, SV_SLIDE);
    sh_go(w, 1);
    st_at("Sales");
    wt_type("New");
    tk_key(' ');
    while (tui_step(0))
        ;
    CHECK(w->stale != 0);
    wt_drain();
    CHECK_EQ(w->stale, 0);
    ASKING(no, tui_cmd(CMD_APP_QUIT, NULL));
    wt_close();
}

static void test_setup(void)
{
    static const Step theme[] = {
        { SK_TAB, 0, 0 }, { ' ', 0, 0 }, { SK_DOWN, 0, 0 },
        { SK_DOWN, 0, 0 },
        { SK_DOWN, 0, 0 }, { SK_ENTER, 0, 0 }, { SK_ENTER, 0, 0 }
    };
    const char *v;

    st_open_mem();
    st_open("v.gs", st_deck);
    CHECK_EQ(gss_print(wt_win()->d->sheet, "slide")->font, PR_HELV + PR_F_BOLD);
    ASKING(theme, wt_cmd(CMD_SHOW_SETUP, NULL));
    v = tx_prop_get(wt_win()->d->tx, "theme");
    CHECK_STR(v != NULL ? v : "", "paper");
    CHECK_EQ(gss_print(wt_win()->d->sheet, "slide")->font, PR_TIMES + PR_F_BOLD);
    CHECK_EQ(wt_cmd(CMD_EDIT_UNDO, NULL), GE_OK);
    CHECK_EQ(gss_print(wt_win()->d->sheet, "slide")->font, PR_HELV + PR_F_BOLD);
    ASKING(no, wt_cmd(CMD_WINDOW_CLOSE, NULL));
    wt_close();
}

/* ---- import and export ---- */

static void test_import(void)
{
    static const char md[] =
        "# Report\n\nWe did well\n\n## Sales\n\n- up\n  - more\n"
        "\nNote: smile\n\n### Costs\n\n1. down\n\n## Table\n\n"
        "| a | b |\n|---|---|\n| 1 | 2 |\n";
    static const char gw[] = "%gus write 1\n@h1 One\n@h2 a\n@h3 b\n@h1 Two\n"
        "@p This prose is much too long to be shown on a slide, so it "
        "belongs into the notes for the speaker and nowhere else.\n";
    TxDoc *tx, *back;
    IoWr w;
    static u8 out[600];

    st_open_mem();
    wt_write("i.md", md);
    CHECK_EQ(sh_import("i.md"), GE_OK);
    wt_drain();
    CHECK_STR(wt_text(), "Report/We did well/Sales/up/more/smile/Costs/down/"
              "Table/a\tb/1\t2");
    CHECK_STR(st_styles(),
              "slide-title p slide li li2 note li ol2 slide-table th tr ");
    CHECK_STR(tx_prop_get(wt_win()->d->tx, "title"), "Report");
    CHECK_EQ(wt_cmd(CMD_FILE_EXPORT, "o.md"), GE_OK);
    CHECK(noted("Saved o.md"));
    CHECK(gus_strstr(wt_read("o.md"), "# Report\n", 0) != NULL);
    CHECK(gus_strstr(wt_read("o.md"), "\n## Sales\n\n- up\n  - more\n", 0) !=
          NULL);
    CHECK(gus_strstr(wt_read("o.md"), "\nNote: smile\n", 0) != NULL);
    /* Written as Markdown and read again it is the same deck. */
    CHECK_EQ(sh_read_file(&tx, "o.md", WF_MD), GE_OK);
    io_wr_mem(&w, out, sizeof out);
    CHECK_EQ(tx_gw_save_as(tx, &w, 0, "show"), GE_OK);
    out[w.len] = 0;
    CHECK(gus_strstr((char *)out, "@slide-title Report\n@p We did well\n"
                     "@slide Sales\n@li up\n@li2 more\n@note smile\n", 0) !=
          NULL);
    CHECK(gus_strstr((char *)out, "@slide-table Table\n@th a\tb\n", 0) !=
          NULL);
    tx_doc_free(tx);
    CHECK_EQ(wt_cmd(CMD_FILE_EXPORT, "o.txt"), GE_OK);
    CHECK(gus_strstr(wt_read("o.txt"), "Sales", 0) != NULL);
    ASKING(no, wt_cmd(CMD_WINDOW_CLOSE, NULL));

    wt_write("i.gw", gw);
    CHECK_EQ(sh_import("i.gw"), GE_OK);
    CHECK_STR(st_styles(), "slide li li2 slide note ");
    CHECK_EQ(sh_to_text(&back, wt_win()->d->tx), GE_OK);
    CHECK(tx_para_count(back->text) == 5);
    tx_doc_free(back);
    ASKING(no, wt_cmd(CMD_WINDOW_CLOSE, NULL));
    wt_close();
}

/* What a theme of slides makes of each look can be read (OWN-12). */
static void test_contrast(void)
{
    const ShTheme *t;
    u16 i, look;

    for (i = 0; (t = sh_theme_no(i)) != NULL; i++)
        for (look = 0; look < 256; look++)
            CHECK(co_check(t->name, (int)look,
                           SCR_ATTR_COLOR(sh_attr(t, (u8)look))));
    CHECK(i >= 4);
}

int main(int argc, char **argv)
{
    st_main(argc, argv);
    GT_RUN(test_list);
    GT_RUN(test_follow);
    GT_RUN(test_outline);
    GT_RUN(test_back);
    GT_RUN(test_slides);
    GT_RUN(test_convert);
    GT_RUN(test_long);
    GT_RUN(test_move_notes);
    GT_RUN(test_save);
    GT_RUN(test_files);
    GT_RUN(test_recovered);
    GT_RUN(test_never_saved);
    GT_RUN(test_views);
    GT_RUN(test_setup);
    GT_RUN(test_import);
    GT_RUN(test_contrast);
    tk_end();
    return GT_END();
}
