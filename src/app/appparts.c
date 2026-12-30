/* appparts.c -- which overlay files are beside GUS.EXE (appparts.h). */
#include "gus.h"
#include "guscore.h"
#include "gusos.h"
#include "gusprint.h"
#include "gustui.h"
#include "guswrite.h"
#include "gusres.h"
#include "appparts.h"
#include <string.h>

static u32 absent;              /* bit i: gus_modules[i] */

int app_module_there(const GusModule *m)
{
    int i;

    if (absent == 0)
        return 1;
    for (i = 0; gus_modules[i]->name != NULL; i++)
        if (gus_modules[i] == m)
            return !(absent >> i & 1);
    return 0;
}

#ifdef GUS_DOS

/* The next word of a text, up to 11 bytes; NULL at its end. */
static const char *word(const char *p, char *to)
{
    u16 n = 0;

    while (*p == ' ')
        p++;
    if (*p == 0)
        return NULL;
    for (; *p && *p != ' '; p++)
        if (n < 11)
            to[n++] = *p;
    to[n] = 0;
    return p;
}

/* STR_PARTS has the names of the files: a, b, c ... STR_NEEDS has the modules and
 * the parts of src/res/, and which files each needs: "calc=ah". */
void app_parts_look(void)
{
    char path[GUS_PATH_MAX], name[16], text[200], *e;
    const char *p;
    OsStat st;
    u16 k, have = 0, bit = 1;

    gus_strlcpy(text, tui_str(STR_PARTS), sizeof text);
    for (p = text; (p = word(p, name)) != NULL; bit <<= 1) {
        gus_strlcat(name, ".OVL", sizeof name);
        if (os_prog_path(path, sizeof path, name) == GE_OK &&
            os_stat(path, &st) == GE_OK)
            have |= bit;
    }
    wr_without_math = !(have >> 7 & 1);
    pr_without_more = !(have & (bit >> 1));     /* MORE is the last one */
    gus_strlcpy(text, tui_str(STR_NEEDS), sizeof text);
    for (p = text; (p = word(p, name)) != NULL; ) {
        e = strchr(name, '=');
        if (e == NULL)
            continue;
        for (*e++ = 0; *e && have >> (*e - 'a') & 1; e++)
            ;
        if (*e == 0)
            continue;
        for (k = 0; gus_modules[k]->name != NULL; k++)
            if (strcmp(gus_modules[k]->name, name) == 0)
                absent |= (u32)1 << k;
        tui_res_drop(name);
    }
}

#endif
