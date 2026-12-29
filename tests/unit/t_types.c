/* t_types.c -- the base types have the sizes the byte-stream rules assume. */
#include "gus.h"
#include "gtest.h"

static void test_sizes(void)
{
    CHECK_EQ(sizeof(u8), 1);
    CHECK_EQ(sizeof(u16), 2);
    CHECK_EQ(sizeof(u32), 4);
    CHECK_EQ(sizeof(i16), 2);
    CHECK_EQ(sizeof(i32), 4);
    CHECK((u32)0xFFFFFFFFUL > 0);
    CHECK((i32)0x7FFFFFFFL > 0);
    CHECK((u16)(0xFFFFU + 1U) == 0);
}

int main(void)
{
    GT_RUN(test_sizes);
    return GT_END();
}
