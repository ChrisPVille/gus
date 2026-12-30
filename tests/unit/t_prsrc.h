/* t_prsrc.h -- a PrSource over a table of paragraphs, for the print tests.
 *
 * Text is split into runs at '|'. A run may start with a letter and ':':
 *   b: bold  i: italic  m: mono  u: underline  s: strike  h: superscript
 *   l: subscript  n: footnote  f: field   (anything else is plain text)
 * With rep > 1 the text is repeated that often, joined by spaces.
 */
#ifndef T_PRSRC_H
#define T_PRSRC_H

#include "gusprint.h"
#include <string.h>

typedef struct TPara {
    PrPara p;
    const char *text;
    u16 rep;
    u16 link;                   /* of all its runs */
} TPara;

typedef struct TSrc {
    const TPara *para;
    u16 count, next;
    const char *at;             /* next run of the current paragraph */
    u16 rep;
    u8 space;
    int fail_after;             /* > 0: next_run fails after that many */
} TSrc;

static int ts_rewind(void *ctx)
{
    ((TSrc *)ctx)->next = 0;
    return GE_OK;
}

static int ts_next_para(void *ctx, PrPara *p)
{
    TSrc *s = (TSrc *)ctx;
    const TPara *t = s->para + s->next;

    if (s->next >= s->count)
        return GE_EOF;
    s->next++;
    *p = t->p;
    s->at = t->text;
    s->rep = t->rep;
    s->space = 0;
    return GE_OK;
}

static int ts_next_run(void *ctx, PrRun *r)
{
    static const char keys[] = "bimushlnfc";
    static const u16 bits[] = {
        PR_R_BOLD, PR_R_ITALIC, PR_R_MONO, PR_R_UNDER, PR_R_STRIKE,
        PR_R_SUPER, PR_R_SUB, PR_R_NOTE, PR_R_FIELD, PR_R_BAR
    };
    TSrc *s = (TSrc *)ctx;
    const TPara *t = s->para + s->next - 1;
    const char *k;
    u16 n = 0;

    if (s->fail_after > 0 && --s->fail_after == 0)
        return GE_IO;
    r->flags = 0;
    r->link = t->link;
    if (s->at == NULL || *s->at == 0) {
        if (s->rep <= 1 || s->at == NULL)
            return GE_EOF;
        s->rep--;
        s->at = t->text;
        r->text = (const u8 *)" ";
        r->len = 1;
        return GE_OK;
    }
    if (s->at[0] != 0 && s->at[1] == ':' &&
        (k = strchr(keys, s->at[0])) != NULL) {
        r->flags = bits[k - keys];
        s->at += 2;
    }
    while (s->at[n] != 0 && s->at[n] != '|' && n < 512)
        n++;
    r->text = (const u8 *)s->at;
    r->len = n;
    s->at += n;
    if (*s->at == '|')
        s->at++;
    return GE_OK;
}

static void ts_init(PrSource *src, TSrc *s, const TPara *para, u16 count)
{
    memset(s, 0, sizeof *s);
    s->para = para;
    s->count = count;
    src->ctx = s;
    src->rewind = ts_rewind;
    src->next_para = ts_next_para;
    src->next_run = ts_next_run;
}

/* Fills t with a paragraph in Times 10/12. */
static TPara *ts_para(TPara *t, const char *text, u16 rep)
{
    memset(t, 0, sizeof *t);
    t->p.size = PR_PT(10);
    t->p.leading = PR_PT(12);
    t->text = text;
    t->rep = rep;
    return t;
}

#endif
