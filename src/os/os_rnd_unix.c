/* os_rnd_unix.c -- random bytes from the system. /dev/urandom is there on both
 * systems and does not wait. On the CMMC-68 what it gives begins with 512 bytes of the
 * machine that built the image and a file that each boot replaces. */
#include "gusos.h"

#include <errno.h>
#include <fcntl.h>
#include <unistd.h>

int os_random(u8 *buf, u16 n)
{
    ssize_t k = 0;
    u16 got = 0;
    int fd;

    do
        fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    while (fd < 0 && errno == EINTR);
    if (fd < 0)
        return GE_IO;
    while (got < n) {
        k = read(fd, buf + got, (size_t)(n - got));
        if (k > 0)
            got = (u16)(got + k);
        else if (k == 0 || errno != EINTR)
            break;
    }
    close(fd);
    return got == n ? 1 : GE_IO;
}
