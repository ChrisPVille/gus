/* relshim.c -- loaded (LD_PRELOAD) into the host build while samples and
 * screenshots are made, so that they are the same on every machine and day:
 *
 *   REL_TIME=N    the clock stands at the Unix time N, and no file is younger
 *   REL_USER=S    the login name
 *
 * and the name of the machine is "gus". The program itself stays as it is.
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static time_t now(void)
{
    const char *s = getenv("REL_TIME");

    return s != NULL ? (time_t)atol(s) : 0;
}

time_t time(time_t *t)
{
    if (t != NULL)
        *t = now();
    return now();
}

char *getlogin(void)
{
    return getenv("REL_USER");
}

int gethostname(char *name, size_t size)
{
    strncpy(name, "gus", size);
    return 0;
}

#define STAT(name, type) \
    int name(type a, struct stat *restrict st) \
    { \
        static int (*f)(type, struct stat *); \
        int rc; \
        if (f == NULL) \
            f = (int (*)(type, struct stat *))dlsym(RTLD_NEXT, #name); \
        rc = f(a, st); \
        if (rc == 0 && st->st_mtime > now()) \
            st->st_mtime = st->st_ctime = now(); \
        return rc; \
    }
STAT(stat, const char *restrict)
STAT(lstat, const char *restrict)
STAT(fstat, int)

int fstatat(int dir, const char *restrict name, struct stat *restrict st, int flags)
{
    static int (*f)(int, const char *, struct stat *, int);
    int rc;

    if (f == NULL)
        f = (int (*)(int, const char *, struct stat *, int))dlsym(RTLD_NEXT, "fstatat");
    rc = f(dir, name, st, flags);
    if (rc == 0 && st->st_mtime > now())
        st->st_mtime = st->st_ctime = now();
    return rc;
}
