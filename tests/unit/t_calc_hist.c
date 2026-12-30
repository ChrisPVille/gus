/* t_calc_hist.c -- the past of a workbook: who changed a cell and when, what
 * differs between versions, going back to one; and a workbook that another
 * session has open. */
#define TC_RANDOM 1
#include "t_calc.h"
#include "ca_hist.h"
#include "ca_ui.h"
#include "gusapp.h"
#include "t_lockhelp.h"
#include "t_calcrnd.h"

/* On DOS linked with the objects of GUS.EXE (OVLTESTS). */
static const GusModule last_module = {
    NULL, NULL, NULL, NULL, NULL, NULL, NULL
};
const GusModule *const gus_modules[] = { &last_module };

static void wipe(void)
{
    char j[GUS_PATH_MAX];

    (void)os_remove("h.gc");
    if (os_path_sidecar(j, sizeof j, "h.gc", 'j') == GE_OK)
        (void)os_remove(j);
}

static void open_file(int flags)
{
    CHECK_EQ(doc_open(&tc_doc, &ca_doctype, "h.gc", flags, NULL), GE_OK);
    tc_b = doc_model(tc_doc);
}

#ifdef GUS_FULL
/* "before>after" of all changes of a cell, with ! for those undone. */
static const char *past(const char *cell)
{
    static char buf[400];
    CaPast *p;
    FmCell at;
    u16 i;

    buf[0] = 0;
    tc_at(cell, &at);
    CHECK_EQ(ca_past_open(&p, tc_doc, &at), GE_OK);
    if (p == NULL)
        return buf;
    for (i = 0; i < p->n; i++) {
        gus_strlcat(buf, i ? " " : "", sizeof buf);
        gus_strlcat(buf, p->change[i].undo ? "!" : "", sizeof buf);
        gus_strlcat(buf, p->change[i].text, sizeof buf);
        gus_strlcat(buf, ">", sizeof buf);
        gus_strlcat(buf, p->change[i].text + strlen(p->change[i].text) + 1,
                    sizeof buf);
        CHECK(p->change[i].time != 0);
        CHECK(p->change[i].author < CA_AUTHORS &&
              p->author[p->change[i].author] != NULL);
    }
    ca_past_free(p);
    return buf;
}

static void t_cell(void)
{
    static const u16 perm[3] = { 1, 2, 0 };
    FmRange r;

    wipe();
    open_file(DOC_CREATE);
    CHECK_EQ(doc_save(tc_doc), GE_OK);
    tc_type("B2", "5");
    tc_type("B2", "=1+2");
    tc_type("B2", "text");
    CHECK_STR(past("B2"), ">5 5>=1+2 =1+2>text");
    CHECK_EQ(doc_undo(tc_doc), GE_OK);
    CHECK_STR(past("B2"), ">5 5>=1+2 =1+2>text !text>=1+2");
    CHECK_STR(past("C2"), "");
    tc_type("B2", "6");
    /* the cell keeps its past wherever it goes */
    ca_begin(&ed, tc_doc);
    ca_shift(&ed, 0, 0, 0, 0, 2);
    ca_shift(&ed, 0, 1, 0, 1, 1);
    CHECK_EQ(ca_end(&ed), GE_OK);
    tc_type("C4", "7");
    CHECK_STR(past("C4"), ">5 5>=1+2 =1+2>text !text>=1+2 =1+2>6 6>7");
    CHECK_STR(past("B2"), "");
    tc_type("C5", "a");
    tc_type("C6", "b");
    tc_range("C4:C6", &r);
    ca_begin(&ed, tc_doc);
    ca_permute(&ed, &r, perm, 3);       /* C6 has what was in C4 */
    CHECK_EQ(ca_end(&ed), GE_OK);
    CHECK_STR(tc_val("C6"), "7");
    CHECK_STR(past("C4"), ">a");
    tc_type("C6", "8");
    CHECK_STR(past("C6"),
              ">5 5>=1+2 =1+2>text !text>=1+2 =1+2>6 6>7 7>8");
    CHECK_EQ(doc_undo(tc_doc), GE_OK);
    CHECK_EQ(doc_undo(tc_doc), GE_OK);
    CHECK_STR(past("C4"),
              ">5 5>=1+2 =1+2>text !text>=1+2 =1+2>6 6>7 7>8 !8>7");
    /* a row that came later has only its own */
    ca_begin(&ed, tc_doc);
    ca_shift(&ed, 0, 0, 0, 3, 1);
    CHECK_EQ(ca_end(&ed), GE_OK);
    tc_type("C4", "new");
    CHECK_STR(past("C4"), ">new");
    /* all of it is there after the file was closed */
    CHECK_EQ(doc_save(tc_doc), GE_OK);
    doc_close(tc_doc);
    open_file(DOC_READONLY);
    CHECK_STR(past("C4"), ">new");
    CHECK_STR(past("C5"),
              ">5 5>=1+2 =1+2>text !text>=1+2 =1+2>6 6>7 7>8 !8>7");
    doc_close(tc_doc);
    wipe();
}

/* One that was never saved has no journal. */
static void t_no_file(void)
{
    static CaDiff diff;
    CaPast *p;
    CaBook *c;
    FmCell at;

    tc_new();
    tc_type("B2", "5");
    c = tc_copy(tc_b, 0);
    tc_at("B2", &at);
    CHECK_EQ(ca_past_open(&p, tc_doc, &at), GE_NOTFOUND);
    CHECK(p == NULL);
    tc_type("C9", "6");
    CHECK_EQ(ca_diff(c, tc_b, &diff), GE_OK);
    CHECK_EQ(diff.n, 1);
    CHECK_EQ(diff.at[0].row, 8);
    ca_book_free(c);
    tc_close();
    (void)os_remove("copy.gc");
}

static void t_sheets(void)
{
    wipe();
    open_file(DOC_CREATE);
    CHECK_EQ(doc_save(tc_doc), GE_OK);
    ca_begin(&ed, tc_doc);
    ca_set_sheet(&ed, 1, "Two", 1);
    CHECK_EQ(ca_end(&ed), GE_OK);
    tc_type("Two!A1", "old");
    tc_type("A1", "other");
    ca_begin(&ed, tc_doc);
    ca_set_sheet(&ed, 1, NULL, -1);
    ca_set_sheet(&ed, 1, "Again", 0);
    CHECK_EQ(ca_end(&ed), GE_OK);
    tc_type("Again!A1", "new");
    CHECK_STR(past("Again!A1"), ">new");
    CHECK_STR(past("Sheet1!A1"), ">other");
    doc_discard(tc_doc);
    wipe();
}

static void t_versions(void)
{
    static CaDiff diff;
    DocHist *h;
    Doc *v;
    u32 sum[3], now;
    u16 i, k;

    wipe();
    tc_seed = 5;
    open_file(DOC_CREATE);
    ca_begin(&ed, tc_doc);
    ca_set_sheet(&ed, 1, "Two", 1);
    ca_set_name(&ed, 0, "rate", NULL);
    CHECK_EQ(ca_end(&ed), GE_OK);
    tc_type("H20", "=rate*2");
    for (i = 0; i < 3; i++) {
        for (k = 0; k < 40; k++)
            (void)change();
        CHECK_EQ(doc_save_version(tc_doc, i == 1 ? "second" : ""), GE_OK);
        sum[i] = tc_sum(tc_b, 0);
    }
    tc_type("A1", "later");
    ca_begin(&ed, tc_doc);
    ca_set_sheet(&ed, 2, "Three", 0);
    ca_set_sheet(&ed, 1, "Zwei", 2);
    CHECK_EQ(ca_end(&ed), GE_OK);
    tc_type("Three!B1", "=Zwei!A1");
    now = tc_sum(tc_b, 0);
    CHECK_EQ(doc_hist_open(&h, tc_doc), GE_OK);
    CHECK(doc_hist_count(h) >= 3);
    for (i = 0; i < 3; i++) {
        CHECK_EQ(doc_hist_load(h, i, &v), GE_OK);
        CHECK(tc_sum(doc_model(v), 0) == sum[2 - i]);
        CHECK_EQ(ca_diff(doc_model(v), tc_b, &diff), GE_OK);
        CHECK(diff.n >= 2);
        CHECK_EQ(doc_restore(tc_doc, v, ca_morph), GE_OK);
        CHECK(tc_sum(tc_b, 0) == sum[2 - i]);
        CHECK_EQ(ca_diff(doc_model(v), tc_b, &diff), GE_OK);
        CHECK_EQ(diff.n, 0);
        doc_close(v);
        CHECK_EQ(doc_undo(tc_doc), GE_OK);
        CHECK(tc_sum(tc_b, 0) == now);
    }
    doc_hist_close(h);
    doc_discard(tc_doc);
    wipe();
}
#endif

/* Two sessions with one workbook (CA-11): the second reads what the first has
 * saved, and cannot change it. */
static void t_locked(void)
{
    DocOpenInfo info;
    Doc *first, *second;
    CaBook *b;
    FmCell at;
    const char *saved;
    char a1;

    wipe();
    open_file(DOC_CREATE);
    tc_type("A1", "1");
    tc_type("A2", "=A1*10");
    CHECK_EQ(doc_save(tc_doc), GE_OK);
    first = tc_doc;
    tc_type("A1", "2");
    CHECK_EQ(doc_save_begin(first), GE_OK);     /* a save point: the file is
                                                 * not rewritten yet */
    CHECK(doc_saving(first));
    tc_type("A1", "3");                         /* and this is not saved */
    b = tc_b;
    CHECK(held("h.gc"));
    CHECK_EQ(doc_open(&second, &ca_doctype, "h.gc", 0, &info), GE_OK);
    CHECK_EQ(info.read_only, 1);
    CHECK_EQ(info.locked_by_other, 1);
    CHECK_EQ(info.lock.mine, 1);
    tc_doc = second;
    tc_b = doc_model(second);
    /* emu2 has no "commit file" (INT 21h, 68h): what one handle has written
     * another does not see there until it is closed. */
    saved = os_names_83() ? tc_src("A1") : "2";
    CHECK(*saved == '1' || *saved == '2');
    a1 = *saved;
    CHECK_EQ(tc_src("A1")[0], a1);
    tc_calc();
    CHECK_STR(tc_val("A2"), a1 == '2' ? "20" : "10");
    tc_at("A1", &at);
    ca_begin(&ed, second);
    (void)ca_type(&ed, &at, "4", NULL);
    CHECK_EQ(ca_end(&ed), GE_PERM);
    CHECK_EQ(tc_src("A1")[0], a1);
    CHECK_EQ(doc_save(second), GE_PERM);
    doc_close(second);
    tc_doc = first;
    tc_b = b;
    CHECK_STR(tc_src("A1"), "3");
    CHECK_EQ(doc_save(first), GE_OK);
    doc_close(first);
    /* when it is free the next one has it */
    CHECK_EQ(doc_open(&tc_doc, &ca_doctype, "h.gc", 0, &info), GE_OK);
    CHECK_EQ(info.read_only, 0);
    tc_b = doc_model(tc_doc);
    CHECK_STR(tc_src("A1"), "3");
    doc_close(tc_doc);
    /* another process, not only another window */
    other_lock("h.gc");
    CHECK_EQ(doc_open(&tc_doc, &ca_doctype, "h.gc", 0, &info), GE_OK);
    CHECK_EQ(info.locked_by_other, 1);
    CHECK_EQ(info.lock.mine, 0);
    tc_b = doc_model(tc_doc);
    CHECK_STR(tc_src("A1"), "3");
    doc_close(tc_doc);
    other_unlock("h.gc");
    wipe();
}

int main(void)
{
    CHECK_EQ(mem_init(300000UL, 160000UL, 0), GE_OK);
#ifdef GUS_FULL
    GT_RUN(t_cell);
    GT_RUN(t_no_file);
    GT_RUN(t_sheets);
    GT_RUN(t_versions);
#endif
    GT_RUN(t_locked);
    CHECK_EQ(mem_check(), GE_OK);
    CHECK_EQ((long)mem_used(), 0L);
    mem_shutdown();
    return GT_END();
}
