/* t_unlz.c -- the unpacker of INSTALL.EXE (LT-7), on good and damaged files. */
#include "gtest.h"
#include "../../tools/release/install/unlz.h"
#include <string.h>

/* Packed by tools/release/floppy.py: the sentence three times, 20 bytes 0, 3, 6
 * and so on, 400 times "z", and "Not the end." */
static const unsigned char packed[] = {
    71, 85, 83, 80, 65, 67, 75, 49, 55, 2, 0, 0, 172, 240, 148, 25,
    255, 84, 104, 101, 32, 103, 97, 114, 100, 223, 101, 110, 44, 32, 116, 11,
    192, 32, 97, 251, 110, 100, 14, 224, 3, 103, 97, 105, 110, 46, 253, 32,
    44, 224, 80, 0, 3, 6, 9, 12, 15, 255, 18, 21, 24, 27, 30, 33,
    36, 39, 127, 42, 45, 48, 51, 54, 57, 122, 0, 224, 255, 134, 247, 78,
    111, 116, 185, 65, 101, 110, 100, 46
};
#define LENGTH 567U

static unsigned char in[sizeof packed], got[LENGTH + 1];
static unsigned at, end, n;
static int full;

static int get(void *ctx)
{
    (void)ctx;
    return at < end ? in[at++] : -1;
}

static int put(void *ctx, const unsigned char *p, unsigned k)
{
    (void)ctx;
    if (full || k > LENGTH + 1 - n)
        return 1;
    memcpy(got + n, p, k);
    n += k;
    return 0;
}

static int unpack(void)
{
    static Lz z;

    memset(&z, 0, sizeof z);
    z.get = get;
    z.put = put;
    at = n = 0;
    return lz_unpack(&z);
}

static void test_good(void)
{
    static const char text[] = "The garden, the garden and the garden again. ";
    unsigned i;

    end = sizeof packed;
    memcpy(in, packed, end);
    CHECK_EQ(unpack(), 0);
    CHECK_EQ(n, LENGTH);
    for (i = 0; i < 3; i++)
        CHECK(memcmp(got + 45 * i, text, 45) == 0);
    for (i = 0; i < 20; i++)
        CHECK_EQ(got[135 + i], 3 * i);
    CHECK(got[155] == 'z' && got[554] == 'z');
    CHECK(memcmp(got + 555, "Not the end.", 12) == 0);
    full = 1;
    CHECK_EQ(unpack(), 2);
    full = 0;
}

static void test_damaged(void)
{
    unsigned i;
    int bit;

    for (end = 0; end < sizeof packed; end++)
        CHECK_EQ(unpack(), 1);
    for (i = 0; i < sizeof packed; i++)
        for (bit = 0; bit < 8; bit++) {
            in[i] ^= (unsigned char)(1 << bit);
            CHECK(unpack() != 0);
            in[i] = packed[i];
        }
}

int main(void)
{
    GT_RUN(test_good);
    GT_RUN(test_damaged);
    return GT_END();
}
