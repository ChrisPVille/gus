/* ffsub.c -- SUBTOTAL(function, areas): one of the functions over cells, but
 * without the rows that a filter hides and without cells that are subtotals
 * themselves. fm_scan leaves them out while c->skip is set. */
#include "form_int.h"
#include "fmwhat.h"

int fm_sub_skips(FmCall *c, const FmCell *at)
{
    const FmHost *h = c->eval->host;
    const u8 *p, *end;
    FmAux *aux;
    u8 code;
    int hid;

    if (h->hidden) {
        hid = h->hidden(h->ctx, at->sheet, at->row);
        if (hid == FM_HID_FILTER || (hid && c->skip == 2))
            return FM_SKIP_ROW;
    }
    aux = fm_aux(c->eval);
    if (!h->code || !aux)
        return 0;
    p = aux->u.code;
    end = p + h->code(h->ctx, at, aux->u.code);
    for (; p < end; p += fm_op_len(p)) {
        code = p[1];
        if (*p == OP_FUNC && code >= MORE_FIRST && code < ADDED &&
            fm_more_def((u8)(code - MORE_FIRST))->fn == ff_sub)
            return FM_SKIP_CELL;
    }
    return 0;
}

int ff_sub(FmCall *c)
{
    static const char what[11] = {      /* 1 .. 11 */
        S_AVERAGE, S_COUNT, S_COUNTA, S_MAX, S_MIN, S_PRODUCT, S_STDEV,
        S_STDEVP, S_SUM, S_VAR, S_VARP
    };
    FmFuncDef d;
    i32 k;
    int rc;

    if (c->skip == 0) {
        rc = fm_arg_value(c, 0);
        if (rc)
            return rc;
    } else {
        c->arg--;                       /* the first one again */
    }
    rc = fm_arg_int(c, 0, &k);
    if (c->skip == 0)
        c->argc--;
    c->arg++;
    if (rc)
        return rc;
    c->skip = (u8)(k > 100 ? 2 : 1);
    if (k > 100)
        k -= 100;
    if (k < 1 || k > 11)
        return FME_VALUE;
    d = *c->def;
    d.what = (u8)what[k - 1];
    c->def = &d;
    rc = ff_stat(c);
    c->def = NULL;                      /* it is set for each call */
    return rc;
}
