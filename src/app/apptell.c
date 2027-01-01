/* apptell.c -- the progress box for reading and writing a file: how far it is
 * comes from the stream itself (gusio.h, tell). */
#include "gus.h"
#include "gusos.h"
#include "gusio.h"
#include "gustui.h"
#include "app_int.h"

#define STEPS 15                /* records between two looks, a mask */

static u32 unit, base;          /* bytes of a thousandth; where `at` begins */
static u8 on;

void app_tell_begin(const char *title, const char *text, u32 size)
{
    tui_progress_begin(title, text);
    unit = size / 1000 + 1;
    base = 0;
    on = 1;
}

void app_tell_end(void)
{
    if (on)
        tui_progress_end();
    on = 0;
}

void app_tell_from(u32 at)
{
    base = at;
}

int app_tell(u32 at)
{
    if (!on)
        return GE_OK;
    at = (base + at) / unit;
    return tui_progress_update((u16)GUS_MIN(at, 990));
}

int app_tell_only(u32 at)
{
    (void)app_tell(at);
    return GE_OK;
}

int app_tell_step(void *rd, u16 added)
{
    u32 at;

    if ((added & STEPS) != 0)
        return GE_OK;
    at = io_rd_tell((const IoRd *)rd);
    /* In the first buffer of an import in UTF-8 it can lie before 0: the
     * text is moved into the room in front of it (gusioch.c). */
    return app_tell(at > 0x7FFFFFFFUL ? 0 : at);
}

u32 app_file_size(const char *path)
{
    OsStat st;

    return os_stat(path, &st) == GE_OK ? st.size : 0;
}

u32 app_open_size(OsFile f)
{
    const i32 n = os_seek(f, 0, OS_SEEK_END);

    os_seek(f, 0, OS_SEEK_SET);
    return n > 0 ? (u32)n : 0;
}
