/* recsay.c -- a record in linear mode (TK-15): what rec_detail_paint() shows
 * as lines "label: value". */
#include "gusrec.h"
#include "gustui.h"
#include "gusmem.h"
#include "gusres.h"
#include <string.h>

void rec_say(const RecSet *s, RecNo no)
{
    char *buf = no != REC_NONE ? (char *)mem_palloc(REC_TEXT_MAX + 1) : NULL;
    const RecField *f;
    const char *v;
    int i;

    for (i = 0; buf != NULL && i < rec_field_count(s); i++) {
        f = rec_field_info(s, i);
        if (rec_hidden(f) || rec_get(s, no, i, buf, REC_TEXT_MAX + 1) == 0)
            continue;
        v = buf;
        if (f->type == REC_T_BOOL)
            v = tui_str(STR_REC_YES);
        else if (f->type == REC_T_REF && strchr(buf, ' ') != NULL)
            v = strchr(buf, ' ') + 1;   /* behind the number */
        tui_say_field(f->label, v);
    }
    mem_pfree(buf);
}
