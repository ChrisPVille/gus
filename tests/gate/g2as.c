/* g2as.c -- for gate G2, on the CMMC-68: starts a command as another user on
 * another terminal, as getty and login would, without a password file entry
 * for each.
 *     g2as UID NAME TTY COMMAND [ARGUMENT]...
 * TTY "-": here, on the terminal of the caller. */
#include <sys/types.h>
#include <sys/ioctl.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    struct termios t;
    uid_t uid;
    int fd;

    if (argc < 5) {
        fprintf(stderr, "usage: g2as uid name tty command...\n");
        return 2;
    }
    uid = (uid_t)atoi(argv[1]);
    if (strcmp(argv[3], "-") == 0) {
        fchown(0, uid, (gid_t)-1);
        fd = 0;
        goto user;
    }
    if (fork() != 0)
        return 0;
    setsid();
    chown(argv[3], uid, (gid_t)-1);
    fd = open(argv[3], O_RDWR | O_NONBLOCK);
    if (fd < 0 || ioctl(fd, TIOCSCTTY, NULL) != 0) {
        perror(argv[3]);
        return 1;
    }
    fcntl(fd, F_SETFL, 0);
    tcgetattr(fd, &t);
    t.c_iflag = ICRNL | IXON | BRKINT;
    t.c_oflag = OPOST | ONLCR;
    t.c_cflag = CS8 | CREAD | CLOCAL;
    t.c_lflag = ECHO | ECHOE | ICANON | ISIG | IEXTEN;
    cfsetspeed(&t, B38400);
    tcsetattr(fd, TCSANOW, &t);
user:
    if (setlogin(argv[2]) != 0 || setgid(100) != 0 || setuid(uid) != 0) {
        perror(argv[2]);
        return 1;
    }
    setenv("LOGNAME", argv[2], 1);
    setenv("USER", argv[2], 1);
    dup2(fd, 0);
    dup2(fd, 1);
    dup2(fd, 2);
    if (fd > 2)
        close(fd);
    execv(argv[4], argv + 4);
    perror(argv[4]);
    return 1;
}
