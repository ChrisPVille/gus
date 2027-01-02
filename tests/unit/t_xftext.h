/* t_xftext.h -- a text that several people change, by hand: for t_doclink.c and
 * t_xfsrv.c. Comes after t_xf.h. */
static u8 op[DOC_OP_MAX];

/* ================= texts ================= */

static void none(Doc *d) { }
static void no_change(Doc *d, int who) { }
static int no_others(Doc *d, int who, int after) { return 1; }
static u32 all_of(Doc *d) { return doc_type(d)->checksum(doc_model(d)); }
static int fine(Doc *d)
{
    return tx_check(((const TxDoc *)doc_model(d))->text) == GE_OK;
}
static void took(int c) { }

static const XfType plain = {
    "write", &ed_doctype_write, none, none, no_change, no_others, all_of, fine,
    took, none
};

static Doc *doc(int c)
{
    return c < 0 ? xf_d : xf_c[c].d;
}

static const TxDoc *model(int c)
{
    return (const TxDoc *)doc_model(doc(c));
}

/* The text with '|' for the ends of paragraphs, without the last one. */
static const char *text(int c)
{
    static char buf[300];
    const TxDoc *d = model(c);
    u16 i, n = (u16)GUS_MIN(tx_len(d->text) - 1, sizeof buf - 1);
    u8 k;

    for (i = 0; i < n; i++) {
        k = tx_char(d->text, i);
        buf[i] = (char)(k == '\n' ? '|' : k);
    }
    buf[n] = '\0';
    return buf;
}

static void start(int clients)
{
    xf = &plain;
    xf_strict = 1;
    CHECK(xf_open(clients));
}

static int put(int c, u32 pos, const char *s, int flags)
{
    return doc_apply(doc(c), op, tx_op_insert(op, sizeof op, pos,
                     (const u8 *)s, (u16)strlen(s), 0), flags);
}

static int del(int c, u32 pos, u32 n, int flags)
{
    return doc_apply(doc(c), op, tx_op_delete(op, sizeof op, pos, n), flags);
}

static void server(void)
{
    while (xf_to != NULL)
        xf_server_step();
}

/* All is sent and has come, and everybody has `want`. */
static void settle(const char *want)
{
    int c;

    xf_quiet();
    xf_same();
    for (c = -1; c < xf_n; c++)
        CHECK_STR(text(c), want);
}
