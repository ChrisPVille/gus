/* gtest.h -- minimal unit-test support. One test program per file:
 *
 *     #include "gtest.h"
 *     static void test_x(void) { CHECK(1 + 1 == 2); CHECK_EQ(f(), 3); }
 *     int main(void) { GT_RUN(test_x); return GT_END(); }
 *
 * The same source runs on the host, under the DOS emulator and inside
 * NetBSD on the CMMC-68 emulator. Output ends with "PASS <name>" or
 * "FAIL <name>"; the exit status is 0 or 1.
 */
#ifndef GTEST_H
#define GTEST_H

#include <stdio.h>
#include <string.h>

static long gt_checks;
static long gt_fails;

#define GT_FAIL_AT() \
    (gt_fails++, printf("FAIL %s:%d: ", __FILE__, (int)__LINE__))

#define CHECK(cond) \
    do { gt_checks++; if (!(cond)) { GT_FAIL_AT(); \
        printf("%s\n", #cond); } } while (0)

/* Integer comparison; both sides are converted to long. */
#define CHECK_EQ(a, b) \
    do { long gt_a = (long)(a), gt_b = (long)(b); gt_checks++; \
        if (gt_a != gt_b) { GT_FAIL_AT(); \
            printf("%s == %s (%ld vs %ld)\n", #a, #b, gt_a, gt_b); } \
    } while (0)

#define CHECK_STR(a, b) \
    do { const char *gt_a = (a), *gt_b = (b); gt_checks++; \
        if (strcmp(gt_a, gt_b) != 0) { GT_FAIL_AT(); \
            printf("%s == %s (\"%s\" vs \"%s\")\n", #a, #b, gt_a, gt_b); } \
    } while (0)

#define CHECK_MEM(a, b, n) \
    do { gt_checks++; if (memcmp((a), (b), (n)) != 0) { GT_FAIL_AT(); \
        printf("memcmp(%s, %s, %s)\n", #a, #b, #n); } } while (0)

#define GT_RUN(fn) \
    do { long gt_before = gt_fails; fn(); \
        if (gt_fails != gt_before) printf("  in %s\n", #fn); } while (0)

#define GT_END() \
    (printf("%s %s (%ld checks, %ld failed)\n", gt_fails ? "FAIL" : "PASS", \
        __FILE__, gt_checks, gt_fails), fflush(stdout), gt_fails ? 1 : 0)

#endif
