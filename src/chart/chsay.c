/* chsay.c -- a chart as text, for linear mode: its kind and title, then a line
 * for each category with the values of all series. */
#include "guschart.h"
#include "guscore.h"
#include <string.h>

#define ROW 300                 /* room that a line may need */
#define NAME 40

static void put_value(const ChData *data, u8 s, u16 i, char *to, int *rc)
{
    FmVal v;

    memset(&v, 0, sizeof v);
    v.type = FMV_NUM;
    to[0] = 0;
    *rc = data->value(data->ctx, s, i, &v.u.n);
    if (*rc == 1)
        (void)fm_format(&v, "", 0, to, NAME, NULL);
}

int ch_text(const ChDesc *d, const ChData *data, const char *words, u16 most,
            char *buf, u16 size)
{
    const char *const last = strrchr(words, ';');
    const u8 series = (u8)(d->kind == CH_PIE ? 1
                           : GUS_MIN(data->series, CH_SERIES));
    char part[NAME], *to;
    u16 i, k;
    u8 s, any;
    int rc;

    for (k = d->kind; k > 0 && strchr(words, ';') != NULL; k--)
        words = strchr(words, ';') + 1;
    gus_strlcpy(buf, words, GUS_MIN(size, (u16)(strcspn(words, ";") + 1)));
    if (d->title[0]) {
        gus_strlcat(buf, ": ", size);
        gus_strlcat(buf, d->title, size);
    }
    for (i = 0; i < data->points && most > 0; i++) {
        to = buf + strlen(buf);
        k = (u16)(size - (to - buf));
        if (k < ROW || i == most) {
            gus_fmt(to, k, last + 1, (unsigned)(data->points - i));
            break;
        }
        if (d->kind == CH_SCATTER) {
            put_value(data, CH_X, i, part, &rc);
            if (rc < 0)
                return rc;
        } else {
            data->label(data->ctx, i, part, sizeof part);
        }
        if (part[0] == 0)
            gus_utoa(i + 1UL, part);
        gus_fmt(to, k, "\n%s:", part);
        for (s = any = 0; s < series; s++) {
            put_value(data, s, i, part, &rc);
            if (rc < 0)
                return rc;
            if (part[0] == 0)
                continue;
            gus_strlcat(to, any ? ", " : " ", k);
            any = 1;
            if (series > 1) {
                u16 n = (u16)strlen(to);

                data->name(data->ctx, s, to + n,
                           (u16)GUS_MIN(k - n, NAME));
                if (to[n] == 0)
                    gus_utoa(s + 1UL, to + n);
                gus_strlcat(to, " ", k);
            }
            gus_strlcat(to, part, k);
        }
        if (!any)
            *to = 0;            /* a gap */
    }
    return GE_OK;
}
