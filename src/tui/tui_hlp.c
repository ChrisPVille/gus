/* tui_hlp.c -- finds topics in the help file (format in tui_int.h). */
#include "gus.h"
#include "guscore.h"
#include "gusos.h"
#include "tui_int.h"
#include <string.h>

static int read_at(OsFile f, u32 off, u8 *buf, u16 n)
{
    if (os_seek(f, (i32)off, OS_SEEK_SET) != (i32)off)
        return GE_IO;
    return os_read(f, buf, n) == (i16)n ? GE_OK : GE_FORMAT;
}

int tui_hlp_find(OsFile f, const char *name, u32 *offset, u16 *len)
{
    u8 b[HLP_ENTRY];
    u16 lo = 0, hi, mid;
    int d, r = read_at(f, 0, b, HLP_HEAD);

    if (r != GE_OK)
        return r;
    if (memcmp(b, HLP_MAGIC, 8) != 0)
        return GE_FORMAT;
    hi = gus_get16(b + 8);
    mid = gus_get16(b + 10);
    while (lo < hi) {
        if (name != NULL)
            mid = (u16)((lo + hi) >> 1);
        r = read_at(f, HLP_HEAD + (u32)mid * HLP_ENTRY, b, HLP_ENTRY);
        if (r != GE_OK)
            return r;
        b[HLP_NAME - 1] = 0;
        d = name != NULL ? strcmp(name, (const char *)b) : 0;
        if (d == 0) {
            *offset = gus_get32(b + HLP_NAME);
            *len = gus_get16(b + HLP_NAME + 4);
            return GE_OK;
        }
        if (d < 0)
            hi = mid;
        else
            lo = (u16)(mid + 1);
    }
    return GE_NOTFOUND;
}
