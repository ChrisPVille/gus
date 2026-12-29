/* os_path.c -- the parts of gusos that are the same on every platform:
 * path text helpers. No system calls. */
#include "gusos.h"
#include "guscore.h"
#include <string.h>

int os_path_join(char *buf, u16 size, const char *dir, const char *name)
{
    u16 n = gus_strlcpy(buf, dir, size);

    if (n >= size)
        return GE_TOOBIG;
    if (n > 0) {
        while (*name == '/' || *name == '\\')
            name++;
        if (buf[n - 1] != '/' && buf[n - 1] != '\\')
            n = gus_strlcat(buf, "/", size);
    }
    if (n >= size || gus_strlcat(buf, name, size) >= size)
        return GE_TOOBIG;
    return GE_OK;
}

const char *os_path_base(const char *path)
{
    const char *base = path;

    for (; *path; path++)
        if (*path == '/' || *path == '\\' || (*path == ':' && os_names_83()))
            base = path + 1;
    return base;
}

const char *os_path_ext(const char *path)
{
    const char *base = os_path_base(path);
    const char *dot = strrchr(base, '.');

    /* A leading dot marks a hidden file, not an extension. */
    return dot != NULL && dot != base ? dot + 1 : base + strlen(base);
}
