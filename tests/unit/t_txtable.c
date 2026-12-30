/* t_txtable.c -- tables in a text: finding them, their cells, the words of
 * their definition (WR-15). */
#include "gus.h"
#include "gtest.h"
#include "gustext.h"
#include "gusmem.h"
#include <string.h>

static TxDoc *doc;

static void add(const char *s, u16 pattr)
{
    u8 op[300];
    const u32 at = tx_len(doc->text) - 1;
    u16 n = 0;

    if (*s) {
        n = tx_op_insert(op, sizeof op, at, (const u8 *)s, (u16)strlen(s), 0);
        CHECK_EQ(tx_op_apply(doc, op, n), GE_OK);
    }
    n = tx_op_insert(op, sizeof op, at + (u32)strlen(s), (const u8 *)"\n", 1,
                     pattr);
    CHECK_EQ(tx_op_apply(doc, op, n), GE_OK);
}

static u32 find(const char *s)
{
    char buf[32];
    u32 at;
    const u16 n = (u16)strlen(s);

    for (at = 0; at + n <= tx_len(doc->text); at++)
        if (tx_read(doc->text, at, (u8 *)buf, n) == n &&
            memcmp(buf, s, n) == 0)
            return at;
    CHECK(0);
    return 0;
}

static void test_cells(void)
{
    u32 row, from, to;
    u16 col = 9;

    CHECK_EQ(tx_doc_new(&doc), GE_OK);
    add("Before", TXS_P);
    add("a\t\tccc", TXS_TR);
    row = find("a\t");
    CHECK_EQ(tx_row_cells(doc->text, row), 3);
    CHECK_EQ(tx_cell_at(doc->text, row, &col), row);
    CHECK_EQ(col, 0);
    CHECK_EQ(tx_cell_at(doc->text, row + 1, &col), row);
    CHECK_EQ(col, 0);
    CHECK_EQ(tx_cell_at(doc->text, row + 2, &col), row + 2);
    CHECK_EQ(col, 1);
    CHECK_EQ(tx_cell_at(doc->text, row + 6, &col), row + 3);
    CHECK_EQ(col, 2);
    CHECK_EQ(tx_cell_end(doc->text, row), row + 1);
    CHECK_EQ(tx_cell_end(doc->text, row + 3), row + 6);
    CHECK(tx_cell_pos(doc->text, row + 4, 1, &from, &to));
    CHECK_EQ(from, row + 2);
    CHECK_EQ(to, row + 2);
    CHECK(tx_cell_pos(doc->text, row, 2, &from, &to));
    CHECK_EQ(from, row + 3);
    CHECK_EQ(to, row + 6);
    CHECK(!tx_cell_pos(doc->text, row, 3, &from, &to));
    tx_doc_free(doc);
}

static void test_find(void)
{
    TxTable t;
    int id;

    CHECK_EQ(tx_doc_new(&doc), GE_OK);
    id = tx_style_id(doc, "table", 1);
    CHECK(id >= TXS_USER);
    add("a\tb", TXS_TR);
    add("Text", TXS_P);
    add("cols=20mm,*,2* align=l,-,r rules=box", (u16)id);
    add("H\tI\tJ", TXS_TH);
    add("K", TXS_TH);
    add("1\t2\t3\t4", TXS_TR);
    add("5", TXS_TH);
    add("Text", TXS_P);
    add("rules=rows", (u16)id);         /* of nothing */
    CHECK(tx_table_at(doc, 1, &t));
    CHECK_EQ(t.def, 0);
    CHECK_EQ(t.from, 0);
    CHECK_EQ(t.to, 4);
    CHECK_EQ(t.rows, 1);
    CHECK_EQ(t.head, 0);
    CHECK_EQ(t.cols, 2);
    CHECK(!tx_table_at(doc, 6, &t));
    CHECK(tx_table_at(doc, find("1\t2"), &t));
    CHECK_EQ(t.def, find("cols="));
    CHECK_EQ(t.from, find("H\tI"));
    CHECK_EQ(t.to, find("5\nT") + 2);
    CHECK_EQ(t.rows, 4);
    CHECK_EQ(t.head, 2);
    CHECK_EQ(t.cols, 4);
    CHECK_EQ(t.width[0], 200);
    CHECK_EQ(t.width[1], 0);
    CHECK_EQ(t.part[1], 1);
    CHECK_EQ(t.part[2], 2);
    CHECK_EQ(t.part[3], 0);
    CHECK_EQ(t.align[0], 1);
    CHECK_EQ(t.align[1], 0);
    CHECK_EQ(t.align[2], 3);
    CHECK_EQ(t.rules, TXR_BOX);
    CHECK(tx_table_at(doc, t.def + 2, &t));     /* from the definition */
    CHECK_EQ(t.rows, 4);
    CHECK(!tx_table_at(doc, find("rules=rows"), &t));
    tx_doc_free(doc);
}

static void test_words(void)
{
    char s[60], v[20];
    TxTable t;

    gus_strlcpy(s, "a=1 bb=two c=3", sizeof s);
    CHECK(tx_word_get(s, "bb", v, sizeof v));
    CHECK_STR(v, "two");
    CHECK(!tx_word_get(s, "b", v, sizeof v));
    CHECK(tx_word_set(s, sizeof s, "bb", NULL));
    CHECK_STR(s, "a=1 c=3");
    CHECK(tx_word_set(s, sizeof s, "a", "9"));
    CHECK_STR(s, "c=3 a=9");
    CHECK(tx_word_set(s, sizeof s, "a", NULL));
    CHECK_STR(s, "c=3");
    CHECK(tx_word_set(s, sizeof s, "c", NULL));
    CHECK_STR(s, "");
    CHECK(tx_word_set(s, sizeof s, "x", "y"));
    CHECK_STR(s, "x=y");
    CHECK(!tx_word_set(s, 8, "long", "word"));
    CHECK_STR(s, "x=y");
    /* What is not known stays. */
    memset(&t, 0, sizeof t);
    t.cols = 3;
    gus_strlcpy(s, "link=x.gj cols=1in align=r", sizeof s);
    tx_table_parse(s, &t);
    CHECK_EQ(t.width[0], 254);
    t.part[1] = 3;
    t.width[2] = 125;
    t.rules = TXR_NONE;
    tx_table_format(&t, s, sizeof s);
    CHECK_STR(s, "link=x.gj cols=25.4mm,3*,12.5mm align=r,-,- rules=none");
    memset(&t, 0, sizeof t);
    tx_table_format(&t, s, sizeof s);
    CHECK_STR(s, "link=x.gj");
}

int main(int argc, char **argv)
{
    os_init(argc, argv);
    CHECK_EQ(mem_init(60000UL, 60000UL, 0), GE_OK);
    GT_RUN(test_cells);
    GT_RUN(test_find);
    GT_RUN(test_words);
    return GT_END();
}
