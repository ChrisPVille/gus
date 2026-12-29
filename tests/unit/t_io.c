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

/* The CRC of both streams, wherever the buffers happen to end. */
static void test_crc(void)
{
    static u8 data[700], wb[64], rb[64], out[700];
    static const u16 sizes[] = { 0, 1, 63, 64, 65, 128, 700 };
    IoWr w;
    IoRd r;
    OsFile f;
    u32 want;
    u16 i, k, n;

    for (i = 0; i < sizeof data; i++)
        data[i] = (u8)(i * 7 + (i >> 8));
    for (k = 0; k < GUS_COUNT(sizes); k++) {
        n = sizes[k];
        want = gus_crc32(0, data, n);
        f = os_open("crc.tmp", OS_RDWR | OS_CREATE | OS_TRUNC);
        CHECK(f >= 0);
        io_wr_file(&w, f, wb, sizeof wb);
        CHECK(!w.crc_on);
        io_wr_crc(&w, 1);
        for (i = 0; i < n / 2; i++)
            io_putc(&w, data[i]);
        io_write(&w, data + i, (u16)(n - i));
        CHECK_EQ(io_flush(&w), GE_OK);
        CHECK_EQ(w.crc, want);
        CHECK_EQ(io_flush(&w), GE_OK);          /* nothing counts twice */
        CHECK_EQ(w.crc, want);
        /* Up to the end of the stream, by bytes and in one piece. */
        CHECK_EQ(os_seek(f, 0, OS_SEEK_SET), 0);
        io_rd_file(&r, f, rb, sizeof rb);
        CHECK(!r.crc_on);
        io_rd_crc(&r, 1);
        for (i = 0; i < n / 2; i++)
            CHECK_EQ(io_getc(&r), data[i]);
        CHECK_EQ(io_read(&r, out, (u16)(n - i)), GE_OK);
        CHECK_EQ(io_getc(&r), -1);
        CHECK_EQ(io_getc(&r), -1);
        CHECK_EQ(r.crc, want);
        os_close(f);
        io_rd_mem(&r, data, n);
        io_rd_crc(&r, 1);
        CHECK_EQ(io_read(&r, out, n), GE_OK);
        CHECK_EQ(io_peek(&r), -1);
        CHECK_EQ(r.crc, want);
        io_wr_mem(&w, out, sizeof out);
        io_wr_crc(&w, 1);
        io_write(&w, data, n);
        CHECK_EQ(io_flush(&w), GE_OK);
        CHECK_EQ(w.crc, want);
    }
    /* A part in the middle; a peeked byte was not delivered. */
    io_rd_mem(&r, data, 700);
    CHECK_EQ(io_read(&r, out, 10), GE_OK);
    CHECK_EQ(r.crc, 0);                         /* off unless asked for */
    io_rd_crc(&r, 1);
    CHECK_EQ(io_read(&r, out, 20), GE_OK);
    CHECK_EQ(io_peek(&r), data[30]);
    io_rd_crc(&r, 0);
    CHECK_EQ(r.crc, gus_crc32(0, data + 10, 20));
    CHECK_EQ(io_read(&r, out, 20), GE_OK);
    CHECK_EQ(r.crc, gus_crc32(0, data + 10, 20));
    io_rd_crc(&r, 1);
    CHECK_EQ(r.crc, 0);
    io_wr_mem(&w, out, sizeof out);
    io_write(&w, data, 10);
    io_wr_crc(&w, 1);
    io_write(&w, data + 10, 20);
    io_wr_crc(&w, 0);
    CHECK_EQ(w.crc, gus_crc32(0, data + 10, 20));
    os_remove("crc.tmp");
}

int main(int argc, char **argv)
{
    os_init(argc, argv);
    GT_RUN(test_mem_roundtrip);
    GT_RUN(test_mem_overflow);
    GT_RUN(test_file);
    GT_RUN(test_crc);
    return GT_END();
}
