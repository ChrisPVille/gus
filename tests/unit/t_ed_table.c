/* t_ed_table.c -- tables in the editor (WR-15): from cell to cell, what
 * Backspace and Enter do there, rows and columns, putting in blocks of cells,
 * and what it looks like. */
#include "gus.h"
#include "gtest.h"
#include "tui_dt.h"
#include "t_ed.h"

static void is(EdView *v, const char *want)
{
    const char *have = eh_text(v);

    if (strcmp(have, want) != 0)
        printf("[%s] instead of [%s]\n", have, want);
    CHECK(strcmp(have, want) == 0);
    CHECK(eh_ok());
}

/* "Up", a table of 2 x 3, "Down". */
static EdView *start(void)
{
    CHECK(tk_open_mem(80, 25));
    eh_open("");
    memset(eh, 0, sizeof eh);
    eh_add("Up\n", 0, 0);
    eh_add("A\tB\tC\n", 0, TXS_TH);
    eh_add("one\ttwo\tthree\n", 0, TXS_TR);
    eh_add("Down", 0, 0);
    return eh_view(0, 0, 1, 80, 22, 0);
}

static void end(void)
{
    eh_close();
}

static void test_move(void)
{
    EdView *v = start();

    ed_goto(v, 3);
    is(v, "Up/|A>B>C/one>two>three/Down");
    tk_type(SK_TAB);
    is(v, "Up/A>{B|>C/one>two>three/Down");
    tk_type(SK_TAB);
    tk_type(SK_TAB);
    is(v, "Up/A>B>C/{one|>two>three/Down");
    CHECK_EQ(eh_cmd(CMD_PARA_PROMOTE), GE_OK);
    is(v, "Up/A>B>{C|/one>two>three/Down");
    /* Up and down go through a column, and past the rules. */
    ed_goto(v, 5);
    tk_type(SK_DOWN);
    is(v, "Up/A>B>C/one>|two>three/Down");
    tk_type(SK_END);
    is(v, "Up/A>B>C/one>two|>three/Down");
    tk_type(SK_HOME);
    is(v, "Up/A>B>C/one>|two>three/Down");
    tk_type(SK_DOWN);
    CHECK_EQ(v->cur, 27);
    tk_type(SK_UP);
    tk_type(SK_UP);
    tk_type(SK_UP);
    is(v, "Up|/A>B>C/one>two>three/Down");
    /* The last cell: a new row. */
    ed_goto(v, 20);
    tk_type(SK_TAB);
    is(v, "Up/A>B>C/one>two>three/|>>/Down");
    CHECK_EQ(eh_cmd(CMD_EDIT_UNDO), GE_OK);
    is(v, "Up/A>B>C/one>two>three/|Down");
    end();
}

static void test_delete(void)
{
    EdView *v = start();

    ed_goto(v, 5);
    tk_type(SK_BKSP);                   /* no cell is lost */
    is(v, "Up/A|>B>C/one>two>three/Down");
    tk_type(SK_BKSP);
    is(v, "Up/|>B>C/one>two>three/Down");
    tk_type(SK_BKSP);
    is(v, "Up|/>B>C/one>two>three/Down");
    tk_type(SK_DEL);
    is(v, "Up|/>B>C/one>two>three/Down");
    /* From the text into the table: the cells lose what they have. */
    ed_select(v, 1, 5);
    tk_type(SK_DEL);
    is(v, "U|/>>C/one>two>three/Down");
    ed_select(v, 7, 13);
    tk_type('x');
    is(v, "U/>>C/ox|>>three/Down");
    CHECK_EQ(eh_cmd(CMD_EDIT_UNDO), GE_OK);
    /* Whole rows go. */
    ed_select(v, 2, 6);
    tk_type(SK_DEL);
    is(v, "U/|one>two>three/Down");
    end();
}

/* A cell holds one paragraph: Enter goes to the cell below and keeps what Tab
 * has selected. */
static void test_enter(void)
{
    EdView *v = start();

    ed_goto(v, 3);
    tk_type(SK_TAB);
    is(v, "Up/A>{B|>C/one>two>three/Down");
    tk_type(SK_ENTER);
    is(v, "Up/A>B>C/one>{two|>three/Down");
    tk_type(SK_ENTER);
    is(v, "Up/A>B>C/one>two>three/|>>/Down");
    tk_type(SK_ENTER);
    is(v, "Up/A>B>C/one>two>three/|/Down");
    end();
}

static void test_rows(void)
{
    EdView *v = start();

    ed_goto(v, 5);
    CHECK_EQ(eh_cmd(CMD_TABLE_BELOW), GE_OK);   /* below a header a plain one */
    is(v, "Up/A>B>C/|>>/one>two>three/Down");
    CHECK_EQ(eh_pattr(v, v->cur) & TXP_STYLE, TXS_TR);
    CHECK_EQ(eh_cmd(CMD_TABLE_DELROW), GE_OK);
    is(v, "Up/A>B>C/|one>two>three/Down");
    CHECK_EQ(eh_cmd(CMD_TABLE_ABOVE), GE_OK);
    is(v, "Up/A>B>C/|>>/one>two>three/Down");
    CHECK_EQ(eh_cmd(CMD_EDIT_UNDO), GE_OK);
    CHECK_EQ(eh_cmd(CMD_TABLE_BELOW), GE_OK);
    is(v, "Up/A>B>C/one>two>three/|>>/Down");
    tk_type(SK_ENTER);                  /* empty and the last: it ends */
    is(v, "Up/A>B>C/one>two>three/|/Down");
    CHECK_EQ(eh_pattr(v, v->cur) & TXP_STYLE, TXS_P);
    /* Header rows. */
    ed_goto(v, 10);
    CHECK_EQ(eh_cmd(CMD_TABLE_HEADER), GE_OK);
    CHECK_EQ(eh_pattr(v, 10) & TXP_STYLE, TXS_TH);
    ed_goto(v, 3);
    CHECK_EQ(eh_cmd(CMD_TABLE_HEADER), GE_OK);
    CHECK_EQ(eh_pattr(v, 3) & TXP_STYLE, TXS_TR);
    CHECK_EQ(eh_pattr(v, 10) & TXP_STYLE, TXS_TR);
    CHECK_EQ(eh_cmd(CMD_PARA_ABOVE), GE_OK);
    is(v, "Up/|/A>B>C/one>two>three//Down");
    ed_goto(v, 5);
    CHECK_EQ(eh_cmd(CMD_TABLE_DELETE), GE_OK);
    is(v, "Up//|/Down");
    end();
}

static void see_why(void)
{
    CHECK(tui_modal() != NULL);
    CHECK(dt_sees("A table row cannot take this style: use Table to"));
    CHECK(dt_sees("Text (Table menu) first"));
    CHECK(!dt_sees("Cannot para.style"));
}

/* A style of text is refused in a row, with the reason and the way out: on the
 * status line and in the box of the palette. */
static void test_row_style(void)
{
    static const char why[] =
        "A table row cannot take this style: use Table to Text (Table menu)"
        " first";
    static const Step pal[] = {
        { SK_ALT | SK_F10, 0, 0 }, { 'p', 0, 0 }, { 'a', 0, 0 },
        { 'r', 0, 0 }, { 'a', 0, 0 }, { '.', 0, 0 }, { 's', 0, 0 },
        { 't', 0, 0 }, { 'y', 0, 0 }, { 'l', 0, 0 }, { 'e', 0, 0 },
        { ' ', 0, 0 }, { 'p', 0, 0 }, { SK_ENTER, 0, 0 },
        { 0, 0, see_why }, { SK_ENTER, 0, 0 }
    };
    EdView *v = start();

    ed_goto(v, 5);
    CHECK_EQ(ed_set_style(v, TXS_H1), GE_UNSUPPORTED);
    CHECK_STR(tui_stat_msg, why);
    tk_drain();
    RUN(pal);
    CHECK_EQ(eh_pattr(v, 5) & TXP_STYLE, TXS_TH);
    end();
}

static void test_columns(void)
{
    EdView *v = start();
    char def[40];

    ed_goto(v, 5);
    CHECK_EQ(eh_cmd(CMD_TABLE_LEFT), GE_OK);
    is(v, "Up/A>|>B>C/one>>two>three/Down");
    CHECK_EQ(eh_cmd(CMD_TABLE_DELCOL), GE_OK);
    is(v, "Up/A>|B>C/one>two>three/Down");
    CHECK_EQ(eh_cmd(CMD_TABLE_RIGHT), GE_OK);
    is(v, "Up/A>B>|>C/one>two>>three/Down");
    CHECK_EQ(eh_cmd(CMD_EDIT_UNDO), GE_OK);
    ed_goto(v, 14);
    CHECK_EQ(eh_cmd(CMD_TABLE_DELCOL), GE_OK);  /* the cursor stays in its row */
    is(v, "Up/A>C/one>|three/Down");
    CHECK_EQ(eh_cmd(CMD_EDIT_UNDO), GE_OK);
    /* Columns are aligned as a whole; that makes the definition. */
    ed_goto(v, 7);
    CHECK_EQ(eh_cmd(CMD_PARA_RIGHT), GE_OK);
    is(v, "Up/align=-,-,r/A>B>|C/one>two>three/Down");
    CHECK_EQ(tx_def_text(v->tx, 3, def, sizeof def), 11);
    CHECK(tx_is_table_def(v->tx, eh_pattr(v, 3)));
    CHECK_EQ(eh_cmd(CMD_TABLE_LEFT), GE_OK);
    is(v, "Up/align=-,-,-,r/A>B>|>C/one>two>>three/Down");
    ed_goto(v, 17);
    CHECK_EQ(eh_cmd(CMD_TABLE_DELCOL), GE_OK);
    is(v, "Up/align=-,-,r/|B>>C/two>>three/Down");
    /* Nobody types into the definition, but it can go. */
    ed_goto(v, 5);
    tk_type('x');
    CHECK_EQ(tx_def_text(v->tx, 3, def, sizeof def), 11);
    CHECK(eh_ok());
    end();
}

/* A block of cells, or of text with TABs, fills the cells from the cursor. */
static void test_paste(void)
{
    static const u8 text[] = "x\ty\nz\n1\t2\t3";
    EdView *v = start();

    ed_goto(v, 5);
    CHECK_EQ(ed_replace_selection(v, text, sizeof text - 1, 0), GE_OK);
    is(v, "Up/A>xB>y/one>z>three/>1>2 3|/Down");
    CHECK_EQ(eh_cmd(CMD_EDIT_UNDO), GE_OK);
    is(v, "Up/A>|B>C/one>two>three/Down");
    /* Rows are pasted as rows. */
    ed_select(v, 9, 23);
    CHECK_EQ(eh_cmd(CMD_EDIT_COPY), GE_OK);
    ed_goto(v, 1);
    CHECK_EQ(eh_cmd(CMD_EDIT_PASTE), GE_OK);
    is(v, "U/one>two>three/|p/A>B>C/one>two>three/Down");
    CHECK_EQ(eh_pattr(v, 3) & TXP_STYLE, TXS_TR);
    end();
}

static void test_new(void)
{
    EdView *v;

    CHECK(tk_open_mem(80, 25));
    eh_open("Text");
    memset(eh, 0, sizeof eh);
    v = eh_view(0, 0, 1, 80, 22, 0);
    CHECK_EQ(ed_table_new(v, 2, 3), GE_OK);
    is(v, "Text/|>>/>>/");
    CHECK_EQ(eh_pattr(v, 5) & TXP_STYLE, TXS_TH);
    CHECK_EQ(eh_pattr(v, 8) & TXP_STYLE, TXS_TR);
    CHECK_EQ(ed_table_new(v, 2, 3), GE_UNSUPPORTED);
    CHECK_EQ(eh_cmd(CMD_EDIT_UNDO), GE_OK);
    CHECK_EQ(tx_len(v->t), 5);
    end();
}

static void test_suggest(void)
{
    EdView *v = start();
    u32 sum;
    u16 n;

    sum = tx_checksum(v->t);
    ed_set_suggest(v, "Ann");
    ed_goto(v, 5);
    tk_type('n');
    tk_type(SK_ENTER);
    CHECK(eh_ok());
    CHECK(tx_sug_count(v->tx) > 0);
    CHECK_EQ(eh_cmd(CMD_TABLE_LEFT), GE_UNSUPPORTED);
    ed_goto(v, 16);
    CHECK_EQ(eh_cmd(CMD_TABLE_DELROW), GE_OK);
    CHECK_EQ(ed_settle_all(v, NULL, 0, 0, NULL, &n), GE_OK);
    CHECK_EQ(tx_checksum(v->t), sum);
    end();
}

/* Values in the place of formulas, objects, long cells, columns of all
 * kinds. */
static void value(void *ctx, EdView *v, u32 from, u32 to, char *buf, u16 size)
{
    gus_fmt(buf, size, "%lu", (unsigned long)(to - from));
}

static int object(void *ctx, EdView *v, const char *style, u32 pos, int line,
                  char *buf, u16 size)
{
    if (strcmp(style, "thing") != 0)
        return 0;
    if (buf != NULL)
        gus_fmt(buf, size, "[line %d]", line);
    return 3;
}

static void golden(const char *name, int vt)
{
    EdHooks h;
    EdView *v;
    int id;

    CHECK(vt ? tk_open_tty("vt100", 80, 24, 9600) : tk_open_mem(80, 24));
    eh_open("");
    memset(eh, 0, sizeof eh);
    v = eh_view(0, 0, 1, 80, 22, 0);
    memset(&h, 0, sizeof h);
    h.cell = value;
    h.object = object;
    ed_set_hooks(v, &h);
    eh_add("A table\n", 0, TXS_H1);
    id = tx_style_id(v->tx, "table", 1);
    eh_add("cols=30mm,*,2*,25mm align=-,c,-,r\n", 0, (u16)id);
    eh_add("Name\tKind\tWhat there is to say\tPrice\n", 0, TXS_TH);
    eh_add("Bolts\tM4\tThey hold together what would fall apart without "
           "them, and more than that\t3.50\n", 0, TXS_TR);
    eh_add("A name that is too long\tM5\t\t=12*2\n", 0, TXS_TR);
    eh_add("Short\n", 0, TXS_TR);
    eh_add("Text.\n", 0, 0);
    eh_add("for the host\n", 0, (u16)tx_style_id(v->tx, "thing", 1));
    eh_add("The end", 0, 0);
    ed_select(v, 90, 110);
    tui_update();
    (void)ed_idle(v);
    CHECK(eh_ok());
    golden_check(name, scr_cell, 80, 24, v->cx + 1, v->cy + 1, 1);
    end();
}

static void test_golden(void)
{
    golden("edit_table_mem", 0);
    golden("edit_table_vt100", 1);
}

int main(int argc, char **argv)
{
    dt_main(argc, argv);
    eh_unused();
    GT_RUN(test_move);
    GT_RUN(test_delete);
    GT_RUN(test_enter);
    GT_RUN(test_rows);
    GT_RUN(test_row_style);
    GT_RUN(test_columns);
    GT_RUN(test_paste);
    GT_RUN(test_new);
    GT_RUN(test_suggest);
    GT_RUN(test_golden);
    tk_end();
    return GT_END();
}
