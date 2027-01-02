/* eddoc.c -- text documents for the document service. */
#include "ed_int.h"
#include "guscore.h"

static int type_create(void **model)
{
    TxDoc *d;
    int rc = tx_doc_new(&d);

    *model = d;
    return rc;
}

static int type_load(void **model, IoRd *r)
{
    TxDoc *d = NULL;
    int rc = tx_gw_load(&d, r);

    *model = d;
    return rc;
}

static int type_save(void *model, IoWr *w, int crlf)
{
    return tx_gw_save((const TxDoc *)model, w, crlf);
}

static void type_destroy(void *model)
{
    tx_doc_free((TxDoc *)model);
}

static int type_complete(void *model, const u8 *op, u16 n, u8 *out, u16 cap,
                         u16 *outlen)
{
    return tx_op_complete((const TxDoc *)model, op, n, out, cap, outlen);
}

static int type_apply(void *model, const u8 *op, u16 n)
{
    return tx_op_apply((TxDoc *)model, op, n);
}

/* If there is no memory for the property the journal is matched to the file
 * by size and checksum alone. */
static void type_set_rev(void *model, u32 rev)
{
    char buf[12];

    gus_utoa(rev, buf);
    (void)tx_prop_set((TxDoc *)model, "rev", buf);
}

static u32 type_get_rev(void *model)
{
    const char *s = tx_prop_get((const TxDoc *)model, "rev");
    u32 rev = 0;

    /* Not gus_atoi: revisions are unsigned. */
    for (; s != NULL && gus_isdigit((u8)*s); s++)
        rev = rev * 10 + (u32)(*s - '0');
    return rev;
}

/* The styles of a document that are not built in. */
static const char *style_get(void *model, int i)
{
    return tx_style_name((const TxDoc *)model, TXS_USER + i);
}

static int style_set(void *model, int i, const char *name)
{
    return tx_style_renumber((TxDoc *)model, TXS_USER + i, name);
}

static const DocNames style_names = { style_get, style_set };

static void steps_begin(void *model, void *state, int crlf)
{
    ((TxGwStep *)state)->crlf = (u8)crlf;
}

static int steps_step(void *model, void *state, IoWr *w, u16 bytes)
{
    return tx_gw_step((const TxDoc *)model, (TxGwStep *)state, w, bytes,
                      "write");
}

static const DocSteps type_steps = { steps_begin, steps_step, NULL };

const DocType ed_doctype_write = {
    "write", "gw", type_create, type_load, type_save, type_destroy,
    type_complete, type_apply, tx_op_invert, type_set_rev, type_get_rev,
    &style_names, tx_op_join, &type_steps, tx_op_transform, tx_op_bare,
    tx_doc_checksum, 0, &tx_co
};
