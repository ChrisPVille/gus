/* t_spell.h -- shared by the tests of the speller. The current directory
 * serves as home and as library directory; the dictionaries are copied
 * there. (On DOS the program's directory is all of these.) */
#ifndef T_SPELL_H
#define T_SPELL_H

#include "gus.h"
#include "guscore.h"
#include "gusio.h"
#include "gusmem.h"
#include "gusos.h"
#include "sp_int.h"
#include "gtest.h"
#include <stdlib.h>

#ifdef GUS_UNIX
extern int putenv(char *);
#endif

static u16 sp_buf[1024];            /* aligned for reading */

int copy_file(const char *from, const char *to)
{
    OsFile a = os_open(from, OS_RD), b;
    i16 n;
    int ok = 1;

    if (a < 0)
        return 0;
    b = os_open(to, OS_WR | OS_CREATE | OS_TRUNC);
    while (b >= 0 && ok && (n = os_read(a, sp_buf, sizeof sp_buf)) > 0)
        ok = os_write(b, sp_buf, (u16)n) == n;
    os_close(a);
    return b >= 0 && os_close(b) == GE_OK && ok;
}

static int spell_setup(int argc, char **argv)
{
#ifdef GUS_UNIX
    static char home[GUS_PATH_MAX + 8] = "HOME=";
    static char lib[GUS_PATH_MAX + 8] = "GUSLIB=";
    static const char *const names[] = {
        "spelltst.gsd", "spelltst.txt", "english.gsd"
    };
    char dir[GUS_PATH_MAX], path[GUS_PATH_MAX];
    u16 i;
#endif

    os_init(argc, argv);
#ifdef GUS_UNIX
    if (os_dir_lib(dir, sizeof dir) != GE_OK)
        return 0;
    for (i = 0; i < GUS_COUNT(names); i++)
        if (os_path_join(path, sizeof path, dir, names[i]) != GE_OK ||
            (!copy_file(path, names[i]) && i < 2)) {
            printf("no %s: is GUSLIB set?\n", names[i]);
            return 0;
        }
    os_getcwd(home + 5, GUS_PATH_MAX);
    os_getcwd(lib + 7, GUS_PATH_MAX);
    putenv(home);
    putenv(lib);
    os_init(argc, argv);
#endif
    return mem_init(60000UL, 40000UL, 256) == GE_OK;
}

/* sp_check and friends on C strings. */
static int check(const char *w)
{
    return sp_check((const u8 *)w, (u16)strlen(w));
}

#endif
