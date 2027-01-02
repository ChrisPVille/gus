/* t_ser.c -- the serial line of gusos. On Unix a command on a pseudo-terminal
 * stands for the other end; opening a device is tried by the smoke test. The
 * chip of a PC is tested by t_uart.c. */
#include "gus.h"
#include "gusos.h"
#include "guscore.h"
#include "gtest.h"

static OsSerSet set = { 9600, 8, 'N', 1, OS_SER_XON };
static u8 room[512];
static u8 in[4096];
static u16 nin;

/* Reads until `text` has come, for at most 30 seconds. */
static int come(const char *text)
{
    const u32 t0 = os_ticks();
    i16 r;

    while (os_ticks() - t0 < 30000) {
        r = os_ser_read(in + nin, (u16)(sizeof in - 1 - nin));
        if (r < 0)
            return 0;
        nin = (u16)(nin + r);
        in[nin] = 0;
        if (strstr((const char *)in, text) != NULL)
            return 1;
        if (r == 0)
            os_sleep(10);
    }
    return 0;
}

static void test_errors(void)
{
    OsSerInfo i;

    os_ser_close();                     /* nothing open: no harm */
    CHECK_EQ(os_ser_read(in, 10), GE_EOF);
    CHECK_EQ(os_ser_write(in, 10), GE_EOF);
    os_ser_info(&i);
    CHECK_EQ(i.open, 0);
    CHECK(os_ser_open("nosuch", &set, room, sizeof room) != GE_OK);
    CHECK(os_ser_open("COM9", &set, room, sizeof room) != GE_OK);
    CHECK_EQ(os_ser_set(&set), GE_IO);
}

static void test_command(void)
{
    static const char hello[] = "printf 'ready\\n'; stty size; exec cat";
    OsSerInfo i;
    int st, r;
    u32 t0;

    r = os_ser_run(hello, 71, 19);
    if (r == GE_UNSUPPORTED)
        return;                         /* DOS */
    CHECK_EQ(r, GE_OK);
    CHECK_EQ(os_ser_run(hello, 80, 24), GE_BUSY);
    CHECK(come("ready"));
    CHECK(come("19 71"));
    os_ser_info(&i);
    CHECK_EQ(i.open, 2);
    CHECK_EQ(os_ser_write((const u8 *)"abc\n", 4), 4);
    CHECK(come("abc\r\nabc"));          /* the echo, and cat */

    /* A helper has the line for itself. */
    nin = 0;
    CHECK_EQ(os_ser_help("printf 'from helper\\n'; echo told >&2; exit 5",
                         "messages"), GE_OK);
    t0 = os_ticks();
    while ((r = os_ser_helped(&st, 0)) == 0 && os_ticks() - t0 < 30000)
        os_sleep(10);
    CHECK_EQ(r, 1);
    CHECK_EQ(st, 5);
    CHECK(come("from helper"));
    CHECK_EQ(os_ser_help("sleep 60", "messages"), GE_OK);
    CHECK_EQ(os_ser_helped(&st, 0), 0);
    t0 = os_ticks();
    while ((r = os_ser_helped(&st, 1)) == 0 && os_ticks() - t0 < 30000)
        os_sleep(10);
    CHECK_EQ(r, 1);
    os_ser_close();

    /* The end of the command is noticed. */
    nin = 0;
    CHECK_EQ(os_ser_run("echo bye", 80, 24), GE_OK);
    CHECK(come("bye"));
    t0 = os_ticks();
    while ((r = os_ser_read(in, 10)) >= 0 && os_ticks() - t0 < 30000)
        os_sleep(10);
    CHECK_EQ(r, GE_EOF);
    os_ser_close();
    os_ser_info(&i);
    CHECK_EQ(i.open, 0);
}

int main(int argc, char **argv)
{
    CHECK_EQ(os_init(argc, argv), GE_OK);
    GT_RUN(test_errors);
    GT_RUN(test_command);
    os_shutdown();
    return GT_END();
}
