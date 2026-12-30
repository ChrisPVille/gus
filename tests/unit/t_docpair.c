/* t_docpair.c -- two processes and one document (Unix): one session has saved
 * and is writing the file (DR-18, stage 2), and stands still at each step of
 * it; the other opens the document, reads it, exports it in batch mode, copies
 * it. All must get what was saved. Then the first is killed. */
#include "gus.h"
#include "gtest.h"
#ifdef GUS_UNIX
#include "t_wr.h"
#include "doc_int.h"
#include "t_child.h"

#define PARAS 400

static char prog[GUS_PATH_MAX];

static int batch(const char *a1, const char *a2, const char *out)
{
    static char name[] = "write", o[] = "-o", in[] = "p.gw";
    static char w1[12], w2[12], w3[20];
    char *argv[7];

    argv[0] = name;
    argv[1] = w1;
    argv[2] = w2;
    argv[3] = o;
    argv[4] = w3;
    argv[5] = in;
    argv[6] = NULL;
    gus_strlcpy(w1, a1, sizeof w1);
    gus_strlcpy(w2, a2, sizeof w2);
    gus_strlcpy(w3, out, sizeof w3);
    return write_module.batch(6, argv);
}

static int has(const char *path, const char *text)
{
    static char b[200];
    OsFile f = os_open(path, OS_RD);
    i16 n = f >= 0 ? os_read(f, b, sizeof b - 1) : 0;

    if (f >= 0)
        os_close(f);
    b[GUS_MAX(n, 0)] = 0;
    return strstr(b, text) != NULL;
}

/* The first words of a document. */
static const char *start_of(const TxDoc *tx)
{
    static char s[12];
    u8 b[12];
    u16 attr, n = tx_run(tx->text, 0, b, sizeof b - 1, &attr);

    memcpy(s, b, n);
    s[n] = 0;
    n = (u16)strcspn(s, " \n");
    s[n] = 0;
    return s;
}

/* The other session: goes on until the step that the file "step" names, then
 * says that it is ready and waits. */
static void hold(void)
{
    u8 op[60];
    char b[4];
    Doc *d;
    u32 t = 1000;
    OsFile f = os_open("step", OS_RD);
    int step;

    memset(b, 0, sizeof b);
    os_read(f, b, 1);
    os_close(f);
    step = b[0] - '0';
    if (doc_open(&d, &ed_doctype_write, "p.gw", 0, NULL) != GE_OK ||
        doc_apply(d, op, tx_op_insert(op, sizeof op, 0,
                  (const u8 *)"Newest ", 7, 0), 0) != GE_OK ||
        doc_save_begin(d) != GE_OK ||
        doc_apply(d, op, tx_op_insert(op, sizeof op, 0,
                  (const u8 *)"Unsaved ", 8, 0), 0) != GE_OK ||
        doc_flush(d) != GE_OK)
        return;
    doc_tick(d, t);
    doc_tick(d, t + 600);
    while (step > 0 && (d->job == NULL || d->job->step < step))
        if (!doc_idle(d))
            return;
    if (step == JS_STEP)
        doc_idle(d);                    /* a part of the new file is there */
    child_ready();
}

static void test_step(int step)
{
    char b[2], buf[GUS_PATH_MAX], journal[GUS_PATH_MAX];
    DocOpenInfo info;
    void *model;
    Doc *d;
    OsFile f;
    OsStat st;

    b[0] = (char)('0' + step);
    f = os_open("step", OS_WR | OS_CREATE | OS_TRUNC);
    os_write(f, b, 1);
    os_close(f);
    child_start(prog);
    CHECK(has("p.gw", "@p Old"));           /* the file is as it was */
    CHECK(!has("p.gw", "Newest"));
    /* A window. */
    CHECK_EQ(doc_open(&d, &ed_doctype_write, "p.gw", 0, &info), GE_OK);
    CHECK(info.read_only && info.locked_by_other && !info.completed);
    CHECK_STR(start_of((const TxDoc *)doc_model(d)), "Newest");
    doc_close(d);
    /* Links, imports, notes. */
    CHECK_EQ(doc_read(&model, &ed_doctype_write, "p.gw"), GE_OK);
    CHECK_STR(start_of((const TxDoc *)model), "Newest");
    tx_doc_free((TxDoc *)model);
    /* The command line. */
    CHECK_EQ(batch("--export", "txt", "exp.txt"), 0);
    CHECK(has("exp.txt", "Newest Old"));
    CHECK_EQ(batch("--export", "ps", "exp.ps"), 0);
    CHECK(has("exp.ps", "%!PS"));
    /* Who reads the bytes. */
    CHECK_EQ(doc_check("p.gw"), GE_LOCKED);
    CHECK_EQ(doc_settle("p.gw"), GE_LOCKED);
    CHECK_EQ(doc_as_saved("p.gw", buf, sizeof buf), 1);
    CHECK(has(buf, "Newest Old"));
    CHECK(!has(buf, "Unsaved"));
    os_remove(buf);
    child_kill();
    /* Now it is ours to complete, and the rest of the work is there. */
    CHECK_EQ(doc_check("p.gw"), GE_BUSY);
    CHECK_EQ(batch("--export", "txt", "exp.txt"), 0);
    CHECK(has("exp.txt", "Newest Old"));
    CHECK_EQ(doc_as_saved("p.gw", buf, sizeof buf), 0);
    CHECK(has("p.gw", "@p Newest Old"));
    CHECK(!has("p.gw", "Unsaved"));
    CHECK_EQ(doc_check("p.gw"), GE_OK);
    CHECK_EQ(doc_open(&d, &ed_doctype_write, "p.gw", 0, &info), GE_OK);
    CHECK(info.recovered && !info.read_only);
    CHECK_STR(start_of((const TxDoc *)doc_model(d)), "Unsaved");
    doc_discard(d);
    CHECK_EQ(os_path_sidecar(journal, sizeof journal, "p.gw", 'j'), GE_OK);
    CHECK_EQ(jr_alt_path(buf, sizeof buf, journal, 't'), GE_OK);
    CHECK_EQ(os_stat(buf, &st), GE_NOTFOUND);
    os_remove("p.gw");
    os_remove(journal);
}

static void make_file(void)
{
    static const char text[] = "@p Old text that fills a paragraph.\n";
    OsFile f = os_open("p.gw", OS_WR | OS_CREATE | OS_TRUNC);
    int i;

    os_write(f, "%gus write 1\n", 13);
    for (i = 0; i < PARAS; i++)
        os_write(f, text, sizeof text - 1);
    os_close(f);
}

static void test_pair(void)
{
    int step;

    for (step = JS_OPEN; step <= JS_RENAME; step++) {
        make_file();
        test_step(step);
    }
    os_remove("step");
    os_remove("exp.txt");
    os_remove("exp.ps");
}

int main(int argc, char **argv)
{
    wt_main(argc, argv);
    if (argc > 1 && strcmp(argv[1], "hold") == 0) {
        hold();
        return 0;
    }
    os_path_abs(prog, sizeof prog, argv[0]);
    /* The module tells the document service of its type. */
    CHECK_EQ(app_module_use(&write_module), GE_OK);
    GT_RUN(test_pair);
    app_reset();
    tk_end();
    return GT_END();
}
#else
int main(void)
{
    return GT_END();                    /* one process at a time */
}
#endif
