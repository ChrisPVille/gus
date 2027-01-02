/* apptitle.c -- the long title of a document, which stands in its header
 * ("%title ..."), beside a file name of eight letters (FF-5, LT-4). */
#include "gus.h"
#include "guscore.h"
#include "guschar.h"
#include "gusmem.h"
#include "gusio.h"
#include "gusos.h"
#include "app_int.h"
#include <string.h>

#define HEAD_LINES 64           /* a title further down is not looked for */

int app_title(const char *path, char *buf, u16 size)
{
    static const char *const exts[] = { "gw", "gs", "gc", "grf", "gss" };
    char line[APP_TITLE_MAX + 8];
    u8 b[256];
    OsFile f;
    IoRd r;
    int i, more, first = 1;
    i16 n;

    buf[0] = 0;
    for (i = 0; gus_stricmp(os_path_ext(path), exts[i]) != 0;)
        if (++i == (int)GUS_COUNT(exts))
            return 0;
    f = os_open(path, OS_RD);
    if (f < 0)
        return 0;
    io_rd_file(&r, f, b, sizeof b);
    io_rd_chars(&r, IO_CH_KEEP, 0);
    for (i = 0; i < HEAD_LINES; i++) {
        n = io_get_line(&r, line, sizeof line, &more);
        if ((n < 0 && n != GE_TOOBIG) || line[0] != '%' ||
            (first && strncmp(line, "%gus ", 5) != 0))
            break;
        first = 0;
        if (strncmp(line, "%title ", 7) == 0) {
            gus_strlcpy(buf, line + 7, size);
            break;
        }
        while (n == GE_TOOBIG)
            n = io_get_line(&r, line, sizeof line, &more);
    }
    os_close(f);
    return buf[0] != 0;
}

void app_caption(char *buf, u16 size, const char *name, const char *title)
{
    gus_strlcpy(buf, name, size);
    if (title != NULL && *title && gus_stricmp(title, name) != 0) {
        gus_strlcat(buf, " - ", size);
        gus_strlcat(buf, title, size);
    }
}

/* ================= names of eight letters ================= */

/* The letters and digits of a title, words run together: "The Garden, 2nd
 * Year" is THEGARDE. Returns their number. */
static u16 squeeze(char *out, const char *title)
{
    static const char *const devices[] = {
        "CON", "PRN", "AUX", "NUL", "CLOCK", "LPT1", "LPT2", "LPT3", "COM1",
        "COM2", "COM3", "COM4"
    };
    u16 n = 0, i;
    u8 c;

    for (; *title && n < 8; title++) {
        c = (u8)*title;
        if (c >= 128)           /* an accent is left out: CAFE */
            c = ch_like(c);
        else if (c == '{')      /* {u+0141} is L */
            c = ch_tag_letter(&title);
        if (gus_isalnum(c) || c == '_' || c == '-')
            out[n++] = (char)gus_toupper(c);
    }
    out[n] = 0;
    for (i = 0; i < GUS_COUNT(devices); i++)
        if (strcmp(out, devices[i]) == 0) {
            out[n++] = '_';
            out[n] = 0;
        }
    if (n == 0) {
        gus_strlcpy(out, "GUSDOC", 9);
        n = 6;
    }
    return n;
}

int app_name_83(char *path, u16 size, const char *dir, const char *title,
                const char *ext)
{
    char stem[10], name[16], digits[12];
    OsStat st;
    u16 n = squeeze(stem, title), k, room;
    u32 i;
    int r;

    for (i = 1; i < 1000; i++) {
        k = (u16)(i > 1 ? gus_utoa(i, digits) : 0);
        room = (u16)GUS_MIN(n, 8 - k);
        digits[k] = 0;
        memcpy(name, stem, room);
        name[room] = 0;
        gus_strlcat(name, digits, sizeof name);
        gus_strlcat(name, ".", sizeof name);
        gus_strlcat(name, ext, sizeof name);
        for (k = 0; os_names_83() == 0 && name[k]; k++)
            name[k] = (char)gus_tolower((u8)name[k]);
        r = os_path_join(path, size, dir, name);
        if (r != GE_OK)
            return r;
        r = os_stat(path, &st);
        if (r == GE_NOTFOUND)
            return GE_OK;
        if (r != GE_OK)
            return r;
    }
    return GE_EXISTS;
}

int app_is_83(const char *name)
{
    static const char legal[] = "!#$%&'()-@^_`{}~";
    u16 n, part = 0, max = 8;

    for (n = 0; *name; name++) {
        if (*name == '.') {
            if (part || n == 0)
                return 0;
            part = 1;
            n = 0;
            max = 3;
        } else if (!gus_isalnum((u8)*name) && (u8)*name < 128 &&
                   strchr(legal, *name) == NULL) {
            return 0;
        } else if (++n > max) {
            return 0;
        }
    }
    return part || n > 0;
}

int app_make_name(char *path, u16 size, const char *dir, const char *typed,
                  const char *ext)
{
    char stem[APP_TITLE_MAX];
    const char *e = os_path_ext(typed);
    u16 n = (u16)strlen(typed);

    if (!os_names_83() || app_is_83(typed) || os_names_long(dir))
        return GE_UNSUPPORTED;
    /* "Annual report.gw": the end is no part of the title. */
    if (*e && strlen(e) <= 3)
        n = (u16)(e - typed - 1);
    else
        e = ext;
    gus_strlcpy(stem, typed, (u16)GUS_MIN(n + 1U, sizeof stem));
    return app_name_83(path, size, dir, stem, e);
}
