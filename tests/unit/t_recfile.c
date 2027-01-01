/* t_recfile.c -- record files: reading, writing, malformed input, values. */
#include "t_rec.h"

#define HEAD "%gus rec 1\n" TR_SCHEMA "\n"

/* What has no changes is written as it was read. */
static void test_round_trip(void)
{
    static const char text[] = HEAD "%title My things\n%zz future header\n"
        "%next 40\n%rev 7\n"
        "@12\tAdams\tAnn\t5\t2001-02-03\thigh\ta,b\t1\t2026-01-02 03:04\t"
        "one\\ntwo \\\\ three\\tfour \\q\textra\tcolumns\n"
        "@3\tbell\tBob\n@9\tBell\tBob\n@2\tCole\n@39\n"
        "&unknown line\n$another\n";
    void *m;
    RecSet *s;
    char buf[80];
    i32 v;

    CHECK_EQ(tr_read(&m, text), GE_OK);
    s = (RecSet *)m;
    CHECK_EQ(rec_count(s), 5);
    CHECK(s->lined);
    CHECK_EQ(s->next, 40);
    CHECK_EQ(rec_type_get_rev(m), 7);
    CHECK_STR(tr_text(m, 0), text);
    CHECK_STR(tr_field(s, 12, F_NOTE), "one\ntwo \\ three\tfour \\q");
    CHECK_STR(tr_field(s, 39, F_NAME), "");
    CHECK_STR(tr_field(s, 77, F_NAME), "");
    rec_prop(s, "title", buf, sizeof buf);
    CHECK_STR(buf, "My things");
    rec_prop(s, "titl", buf, sizeof buf);
    CHECK_STR(buf, "");
    CHECK(rec_get_num(s, rec_find(s, 12), F_SIZE, &v) && v == 5);
    CHECK(rec_get_num(s, rec_find(s, 12), F_KIND, &v) && v == 2);
    CHECK(rec_get_num(s, rec_find(s, 12), F_BORN, &v) &&
          v == gus_days_from_civil(2001, 2, 3));
    CHECK(rec_get_num(s, rec_find(s, 12), F_AT, &v) &&
          v == gus_days_from_civil(2026, 1, 2) * 1440 + 184);
    CHECK(!rec_get_num(s, rec_find(s, 2), F_SIZE, &v));
    CHECK(rec_has_tag(s, rec_find(s, 12), F_CAT, "B"));
    CHECK(!rec_has_tag(s, rec_find(s, 12), F_CAT, "c"));
    rec_type_destroy(m);
    CHECK_EQ(mem_used(), 0);
}

static void test_crlf(void)
{
    void *m;

    CHECK_EQ(tr_read(&m, "%gus rec 1\r\n%schema toy\r\n%field name text N"
                     "\r\n@1\tA\r\n\r\n@2\tB"), GE_OK);
    CHECK_EQ(rec_count((RecSet *)m), 2);
    CHECK_STR(tr_field((RecSet *)m, 1, 0), "A");
    CHECK_STR(tr_field((RecSet *)m, 2, 0), "B");
    /* The fields that the file lacks came after its own. */
    CHECK_EQ(rec_field((RecSet *)m, "note"), F_NOTE);
    CHECK(gus_strstr(tr_text(m, 1), "%rev 0\r\n@1\tA\r\n@2\tB\r\n", 0));
    rec_type_destroy(m);
}

/* A file of a newer version: other fields, in another order. */
static void test_schema(void)
{
    void *m;
    RecSet *s;
    char buf[20];

    CHECK_EQ(tr_read(&m, "%gus rec 1.4\n%schema toy\n%sort -born name\n"
                     "%field color hue(3):7 Colour of it\n"
                     "%field name text\n%field born date B\n"
                     "@1\tred\tZoe\t1999-01-01\n@2\tblue\tAl\t2005-01-01\n"),
             GE_OK);
    s = (RecSet *)m;
    CHECK_EQ(rec_field(s, "name"), 1);
    CHECK_EQ(rec_field(s, "nothing"), -1);
    CHECK_EQ(rec_field_info(s, 0)->type, REC_T_TEXT);
    CHECK_EQ(rec_field_info(s, 0)->width, 7);
    CHECK_STR(rec_field_info(s, 0)->label, "Colour of it");
    CHECK_STR(rec_field_info(s, 1)->label, "name");
    CHECK_EQ(s->sort.n, 2);
    CHECK_EQ(s->sort.desc, 1);
    CHECK(!s->lined);
    CHECK(rec_choice(s, rec_field(s, "kind"), 1, buf, sizeof buf));
    CHECK_STR(buf, "normal");
    CHECK(!rec_choice(s, rec_field(s, "kind"), 3, buf, sizeof buf));
    /* Saved in its order. */
    CHECK(gus_strstr(tr_text(m, 0), "@2\tblue\tAl\t2005-01-01\n@1\tred", 0));
    CHECK(gus_strstr(tr_out, "%field color hue(3):7 Colour of it\n", 0));
    rec_type_destroy(m);
}

static void test_ids(void)
{
    void *m;
    RecSet *s;

    CHECK_EQ(tr_read(&m, HEAD "@5\tA\n@5\tB\n@\tC\n@0\tD\n@8197\tE\n"
                     "@99999999999\tF\n@7x\tG\n"), GE_OK);
    s = (RecSet *)m;
    CHECK_EQ(rec_count(s), 7);
    CHECK_STR(tr_field(s, 5, F_NAME), "A");
    CHECK_STR(tr_field(s, 8197, F_NAME), "E");
    CHECK_STR(tr_field(s, 8198, F_NAME), "B");
    CHECK_STR(tr_field(s, 8199, F_NAME), "C");
    CHECK_STR(tr_field(s, 8200, F_NAME), "D");
    CHECK_STR(tr_field(s, 8201, F_NAME), "F");
    CHECK_STR(tr_field(s, 8202, F_NAME), "7x");
    CHECK_EQ(s->next, 8203);
    rec_type_destroy(m);
}

static void test_bad(void)
{
    static const char *const bad[] = {
        "", "\n", "%gus write 1\n", "%gus rec\n", "%gus rec 0\n",
        "%gus rec 1\n", "%gus rec 1\n%schema other\n", "@1\tA\n"
    };
    u8 *big = (u8 *)mem_palloc(9000);
    void *m;
    IoRd r;
    u16 i;

    for (i = 0; i < GUS_COUNT(bad); i++) {
        CHECK_EQ(tr_read(&m, bad[i]), GE_FORMAT);
        CHECK(m == NULL);
    }
    CHECK_EQ(tr_read(&m, "%gus rec 2\n%schema toy\n"), GE_VERSION);
    /* A record that is too long is refused, not cut. */
    memset(big, 'x', 9000);
    memcpy(big, HEAD "@1\t", strlen(HEAD) + 3);
    io_rd_mem(&r, big, 9000);
    CHECK_EQ(rec_type_load(&m, &r, TR_SCHEMA), GE_TOOBIG);
    /* Damaged bytes do no harm. */
    for (i = 0; i < 9000; i++)
        big[i] = (u8)"@1\t\n%\\x\0"[tr_rand(8)];
    memcpy(big, HEAD, strlen(HEAD));
    io_rd_mem(&r, big, 9000);
    if (rec_type_load(&m, &r, TR_SCHEMA) == GE_OK)
        rec_type_destroy(m);
    mem_pfree(big);
    CHECK_EQ(mem_used(), 0);
    CHECK_EQ(mem_check(), GE_OK);
}

/* Lines that cross the ends of the read buffer. */
static void test_buffers(void)
{
    static u8 io[64];
    static char want[2600];
    void *m;
    IoRd r;
    OsFile f;
    u16 n = 0, i;

    n = gus_fmt(want, sizeof want, "%s", HEAD "%next 41\n%rev 0\n");
    for (i = 0; i < 40; i++)
        n = (u16)(n + gus_fmt(want + n, (u16)(sizeof want - n),
                              "@%d\tname%02d\t%s\n", (int)(40 - i), (int)i,
                              "0123456789abcdefghijklmnopqrstuvwxyz" +
                              tr_rand(30)));
    tr_write("b.grf", want);
    for (i = 16; i <= sizeof io; i++) {
        f = os_open("b.grf", OS_RD);
        io_rd_file(&r, f, io, i);
        CHECK_EQ(rec_type_load(&m, &r, TR_SCHEMA), GE_OK);
        os_close(f);
        CHECK(((RecSet *)m)->lined);
        CHECK_STR(tr_text(m, 0), want);
        rec_type_destroy(m);
    }
    CHECK_EQ(rec_file_schema("b.grf", (char *)io, 20), GE_OK);
    CHECK_STR((char *)io, "toy");
    tr_write("c.grf", "just text\n%schema toy\n");
    CHECK_EQ(rec_file_schema("c.grf", (char *)io, 20), GE_FORMAT);
    CHECK_EQ(rec_file_schema("none.grf", (char *)io, 20), GE_NOTFOUND);
}

static const char *check(int type, const char *text)
{
    static char out[60];
    RecField f;

    memset(&f, 0, sizeof f);
    f.type = (u8)type;
    f.args = "low|normal|high";
    return rec_check(&f, text, gus_days_from_civil(2026, 12, 29), out,
                     sizeof out) == GE_OK ? out : "bad";
}

static void test_values(void)
{
    char buf[24];
    i32 v;

    CHECK_STR(check(REC_T_DATE, "2024-2-29"), "2024-02-29");
    CHECK_STR(check(REC_T_DATE, "2025-02-29"), "bad");
    CHECK_STR(check(REC_T_DATE, " today "), "2026-12-29");
    CHECK_STR(check(REC_T_DATE, "Tomorrow"), "2026-12-30");
    CHECK_STR(check(REC_T_DATE, "+3"), "2027-01-01");
    CHECK_STR(check(REC_T_DATE, "+"), "bad");
    CHECK_STR(check(REC_T_DATE, "7-4"), "2026-07-04");
    CHECK_STR(check(REC_T_DATE, "7"), "bad");
    CHECK_STR(check(REC_T_DATE, ""), "");
    CHECK_STR(check(REC_T_TIME, "905"), "09:05");
    CHECK_STR(check(REC_T_TIME, "9"), "09:00");
    CHECK_STR(check(REC_T_TIME, "23:59"), "23:59");
    CHECK_STR(check(REC_T_TIME, "24:00"), "bad");
    CHECK_STR(check(REC_T_STAMP, "+1 8:30"), "2026-12-30 08:30");
    CHECK_STR(check(REC_T_STAMP, "+1"), "2026-12-30");
    CHECK_STR(check(REC_T_DATE, "12 March 1980"), "1980-03-12");
    CHECK_STR(check(REC_T_DATE, "12.3.1980"), "1980-03-12");
    CHECK_STR(check(REC_T_STAMP, "29 Dec 2026"), "2026-12-29");
    CHECK_STR(check(REC_T_STAMP, "September 12, 1980 10:30"), "1980-09-12 10:30");
    CHECK_STR(check(REC_T_STAMP, "2026-12-29 905"), "2026-12-29 09:05");
    CHECK_STR(check(REC_T_STAMP, "+1 x"), "bad");
    CHECK_STR(check(REC_T_INT, "-12"), "-12");
    CHECK_STR(check(REC_T_INT, "12a"), "bad");
    CHECK_STR(check(REC_T_CHOICE, "HIGH"), "high");
    CHECK_STR(check(REC_T_CHOICE, "hig"), "bad");
    CHECK_STR(check(REC_T_BOOL, "0"), "");
    CHECK_STR(check(REC_T_TAGS, " a , b c,,d "), "a,b c,d");
    rec_num_text(REC_T_STAMP, "", -1, buf, sizeof buf);
    CHECK_STR(buf, "1969-12-31 23:59");
    CHECK(rec_num_parse(REC_T_STAMP, "", buf, &v) && v == -1);
    CHECK(rec_num_parse(REC_T_REF, "", "17 Ada", &v) && v == 17);
}

int main(void)
{
    mem_init(120000UL, 60000UL, 0);
    GT_RUN(test_round_trip);
    GT_RUN(test_crlf);
    GT_RUN(test_schema);
    GT_RUN(test_ids);
    GT_RUN(test_bad);
    GT_RUN(test_buffers);
    GT_RUN(test_values);
    CHECK_EQ(mem_used(), 0);
    mem_shutdown();
    return GT_END();
}
