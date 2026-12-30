/* t_formvec.h -- one conformance vector: for t_form.c and t_formmore.c, which
 * have a Vector, and code, code2, text and other to work in. */
#ifndef T_FORMVEC_H
#define T_FORMVEC_H

static u32 crc;

static int equal(char kind, const char *got, const char *want)
{
    FmVal a, b;
    char x[32], y[32];

    if (strcmp(got, want) == 0)
        return 1;
    memset(&a, 0, sizeof a);
    memset(&b, 0, sizeof b);
    a.type = b.type = FMV_NUM;
    if (fm_num_parse(got, (u16)strlen(got), &a.u.n) != (int)strlen(got) ||
        fm_num_parse(want, (u16)strlen(want), &b.u.n) != (int)strlen(want))
        return 0;
    if (kind != 'A')                    /* two of 17 digits can be right */
        return a.u.n.hi == b.u.n.hi && a.u.n.lo == b.u.n.lo;
    fm_format(&a, "0.00000000000000E+000", 0, x, sizeof x, NULL);
    fm_format(&b, "0.00000000000000E+000", 0, y, sizeof y, NULL);
    return strcmp(x, y) == 0;
}

/* One formula: compiled, evaluated, evaluated in single steps, shown as text
 * and compiled again. */
static void one_vector(const Vector *t)
{
    static const FmCell at = { 0, 15, 0 };
    FmError err;
    FmCell need;
    u16 len, len2, budget, n = 0;
    int rc;

    gt_checks++;
    rc = fm_compile(&t_host, &at, t->a, code, &len, &err);
    if (rc) {
        GT_FAIL_AT();
        printf("%s: not compiled: %d at %d\n", t->a, err.why, err.pos);
        return;
    }
    t_show(fm_eval_now(t_eval, &at, code, len), text);
    crc = gus_crc32(crc, (const u8 *)text, (u16)strlen(text));
    if (!equal(t->kind, text, t->b)) {
        GT_FAIL_AT();
        printf("%s gives %s, not %s\n", t->a, text, t->b);
    }
    /* the same in slices of one operation */
    strcpy(other, text);
    fm_eval_begin(t_eval, &at, code, len);
    do {
        budget = 1;
        rc = fm_eval_run(t_eval, &budget);
        n++;
    } while (rc == FM_MORE && n < 10000);
    fm_eval_need(t_eval, &need);
    CHECK_EQ(rc, FM_DONE);
    t_show(fm_eval_result(t_eval), text);
    CHECK_STR(text, other);
    /* text and back */
    CHECK_EQ(fm_source(&t_host, &at, code, len, other), GE_OK);
    rc = fm_compile(&t_host, &at, other, code2, &len2, &err);
    if (rc || len2 != len || memcmp(code, code2, len) != 0) {
        GT_FAIL_AT();
        printf("%s shown as %s\n", t->a, other);
    }
}

#endif
