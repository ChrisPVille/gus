/* t_io.c -- buffered streams. */
#include "gusio.h"
#include "guscore.h"
#include "gtest.h"

static void test_mem_roundtrip(void)
{
    static u8 buf[256];
    IoWr w;
    IoRd r;
    u32 v;
    char line[16];
    int more;

    io_wr_mem(&w, buf, sizeof(buf));
    io_put_varint(&w, 300);
    io_puts(&w, "abc\r\ndef\n");
    io_puts(&w, "a-long-line-of-text-here\nlast");
    io_printf(&w, "%d!", 42);
    CHECK_EQ(io_wr_err(&w), GE_OK);
    io_rd_mem(&r, buf, w.len);
    CHECK_EQ(io_get_varint(&r, &v), GE_OK);
    CHECK_EQ(v, 300);
    CHECK_EQ(io_get_line(&r, line, sizeof(line), &more), 3);
    CHECK_STR(line, "abc");
    CHECK_EQ(io_get_line(&r, line, sizeof(line), &more), 3);
    CHECK_STR(line, "def");
    CHECK_EQ(io_get_line(&r, line, sizeof(line), &more), GE_TOOBIG);
    CHECK_EQ(more, 1);
    CHECK_STR(line, "a-long-line-of-");
    CHECK_EQ(io_get_line(&r, line, sizeof(line), &more), 9);
    CHECK_EQ(more, 0);
    CHECK_STR(line, "text-here");
    CHECK_EQ(io_get_line(&r, line, sizeof(line), &more), 7);
    CHECK_STR(line, "last42!");
    CHECK_EQ(io_get_line(&r, line, sizeof(line), &more), GE_EOF);
    CHECK_EQ(io_getc(&r), -1);
}

static void test_mem_overflow(void)
{
    u8 buf[4];
    IoWr w;

    io_wr_mem(&w, buf, sizeof(buf));
    io_puts(&w, "12345");
    CHECK_EQ(io_wr_err(&w), GE_TOOBIG);
}

static void test_file(void)
{
    static u8 wb[64], rb[32];
    IoWr w;
    IoRd r;
    OsFile f;
    u16 i;
    u8 c4[4];

    f = os_open("io.tmp", OS_WR | OS_CREATE | OS_TRUNC);
    CHECK(f >= 0);
    io_wr_file(&w, f, wb, sizeof(wb));
    for (i = 0; i < 1000; i++)
        io_putc(&w, (int)(i & 0xFF));
    CHECK_EQ(io_flush(&w), GE_OK);
    CHECK_EQ(io_wr_tell(&w), 1000);
    os_close(f);
    f = os_open("io.tmp", OS_RD);
    CHECK(f >= 0);
    io_rd_file(&r, f, rb, sizeof(rb));
    for (i = 0; i < 996; i++) {
        if (io_getc(&r) != (int)(i & 0xFF))
            break;
    }
    CHECK_EQ(i, 996);
    CHECK_EQ(io_rd_tell(&r), 996);
    CHECK_EQ(io_read(&r, c4, 4), GE_OK);
    CHECK_EQ(c4[3], 999 & 0xFF);
    CHECK_EQ(io_read(&r, c4, 1), GE_EOF);
    os_close(f);
    os_remove("io.tmp");
}

int main(int argc, char **argv)
{
    os_init(argc, argv);
    GT_RUN(test_mem_roundtrip);
    GT_RUN(test_mem_overflow);
    GT_RUN(test_file);
    return GT_END();
}
