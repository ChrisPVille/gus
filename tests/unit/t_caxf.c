/* t_caxf.c -- the transform of Calc (src/calc/caxf.c): two people change a workbook
 * at the same time, and after both changes, in either order, it is the same
 * (docs/phase3/transform.md, 1.1 and 1.6). First each line of the table by hand,
 * then whole undo steps as the editor makes them on random workbooks. */
#define TC_RANDOM
#include "t_calc.h"
#include "t_calcrnd.h"
#include "ca_more.h"
#include "caop.h"
#include "caxf.h"
#include "docxf.h"
#include <stdlib.h>

#ifdef GUS_HOST
#define PAIRS 100000L
#else
#define PAIRS 300L
#endif

/* ================= steps ================= */

/* What the editor gave the document: bare, and in full to take it back. */
static DocOps full, *bare_to;
static int recording;

static void heard(void *ctx, Doc *d, const u8 *op, u16 n, int origin)
{
    u8 *buf, flags;
    u16 len;

    (void)ctx;
    (void)d;
    (void)origin;
    if (!recording)
        return;
    flags = (u8)((bare_to->n > 0 ? DOC_JOIN : 0) |
                 (recording == 1 && ed.derived ? DOC_DERIVED : 0));
    buf = mem_palloc(DOC_OP_MAX);
    CHECK(buf != NULL);
    if (buf == NULL)
        return;
    CHECK_EQ(ca_doctype.bare(op, n, buf, DOC_OP_MAX, &len), GE_OK);
    CHECK_EQ(doc_ops_add(bare_to, buf, len, flags), GE_OK);
    CHECK_EQ(doc_ops_add(&full, op, n, flags), GE_OK);
    mem_pfree(buf);
}

/* Operation i of a list: a copy and its length; the flags. */
static u16 op_at(const DocOps *l, u16 i, u8 *buf, u8 *flags)
{
    const u8 *p = mem_lock(l->h), *op = NULL;
    u16 off = 0, n = 0;

    do
        off = doc_ops_at(p, l->len, off, &op, &n, flags);
    while (off != 0 && i-- > 0);
    CHECK(off != 0);
    memcpy(buf, op, n);
    mem_unlock(l->h);
    return n;
}

static long errors;             /* operations that were refused */

/* Applies a list and keeps what it was in full, if done is not NULL. */
static void apply_list(const DocOps *l, DocOps *done)
{
    u8 *buf = mem_palloc(DOC_OP_MAX), *out = mem_palloc(DOC_OP_MAX), flags;
    u16 i, n, len;
    int rc;

    for (i = 0; i < l->n; i++) {
        n = op_at(l, i, buf, &flags);
        rc = ca_doctype.complete(tc_b, buf, n, out, DOC_OP_MAX, &len);
        if (rc == GE_OK && len > 0) {
            rc = ca_doctype.apply(tc_b, out, len);
            if (rc == GE_OK && done != NULL)
                CHECK_EQ(doc_ops_add(done, out, len, flags), GE_OK);
        }
        if (rc != GE_OK)
            errors++;
    }
    mem_pfree(out);
    mem_pfree(buf);
}

/* Takes full operations back. */
static void unapply(const DocOps *l)
{
    u8 *buf = mem_palloc(DOC_OP_MAX), *out = mem_palloc(DOC_OP_MAX), flags;
    u16 i, n, len;

    for (i = l->n; i-- > 0; ) {
        n = op_at(l, i, buf, &flags);
        if (ca_doctype.invert(buf, n, out, DOC_OP_MAX, &len) != GE_OK ||
            ca_doctype.apply(tc_b, out, len) != GE_OK)
            errors++;
    }
    mem_pfree(out);
    mem_pfree(buf);
}

/* ================= what the transform did ================= */

static long met[8][8], refused[8][8];
static char lost[200];          /* notes: who, what, key and value */
static int refusal;             /* the last pair that did */

static int counted(const u8 *a, u16 an, u8 aflags, const u8 *b, u16 bn,
                   u8 bflags, DocXf *x)
{
    const int rc = ca_transform(a, an, aflags, b, bn, bflags, x);

    met[a[0] & 7][b[0] & 7]++;
    if (rc == DOC_XF_REFUSE) {
        refused[a[0] & 7][b[0] & 7]++;
        refusal = (a[0] & 7) * 10 + (b[0] & 7);
    }
    return rc;
}

static void noted(void *ctx, int what, int loser, const u8 *key, u16 klen,
                  const u8 *value, u16 vlen)
{
    char one[60];
    u16 i, n;

    (void)ctx;
    gus_fmt(one, sizeof one, "%s%c%u", lost[0] ? " " : "",
            loser == DOC_XF_A ? 'a' : 'b', (unsigned)what);
    n = (u16)strlen(one);
    for (i = 0; i < klen && n < 40; i++) {
        gus_fmt(one + n, (u16)(sizeof one - n), i ? ".%u" : ":%u",
                (unsigned)key[i]);
        n = (u16)strlen(one);
    }
    gus_fmt(one + n, (u16)(sizeof one - n), "=%u", (unsigned)vlen);
    gus_strlcat(lost, one, sizeof lost);
}

/* ================= random pairs ================= */

static u16 fresh;               /* numbers given away */

/* What a server would do: nobody gets what another one has. */
static void grants(void)
{
    static const char *const keys[] = {
        "note", "valid", "cond", "sift", "group", "chart", "cross", "whatif",
        "query"
    };
    u16 i;
    u8 id;

    ca_grant_end(tc_b);
    for (i = 0; i < GUS_COUNT(keys); i++)
        CHECK_EQ(ca_grant(tc_b, keys[i], (u16)(20 * fresh + 1), 20), GE_OK);
    CHECK_EQ(ca_grant(tc_b, CA_GRANT_NAME, (u16)(2 * fresh + 2), 2), GE_OK);
    for (i = id = 0; i <= (fresh & 1); id++)
        if (tc_b->sheet[id] == NULL)
            i++;
    CHECK_EQ(ca_grant(tc_b, CA_GRANT_SHEET, (u16)(id - 1), 1), GE_OK);
    fresh++;
}

static void some_range(char *buf, u16 size)
{
    FmRange r;

    where(&r, 20, 8);
    (void)ca_range_text(tc_b, &r, tc_rnd(2), 0, buf, size);
}

/* What change() does not do. */
static int more(void)
{
    static const char *const plain[] = { "header", "page", "freeze", "xyz" };
    static const char *const addressed[] = { "print", "titles", "filter" };
    char text[80], range[30];
    FmRange r;
    FmCell at;
    int id, k;
    u16 no;

    where(&r, 20, 8);
    at.sheet = r.sheet;
    at.row = r.r0;
    at.col = r.c0;
    some_range(range, sizeof range);
    ca_begin(&ed, tc_doc);
    switch (k = tc_rnd(15)) {
    case 0:
    case 1:
        id = ca_sheet_free_id(tc_b);
        gus_fmt(text, sizeof text, "New%u", fresh);
        if (id >= 0 && tc_b->nsheets < 5)
            ca_set_sheet(&ed, (u8)id, text, tc_rnd(tc_b->nsheets + 1U));
        break;
    case 2:
        if (tc_b->nsheets > 2)
            ca_set_sheet(&ed, r.sheet, NULL, -1);
        break;
    case 3:
        gus_fmt(text, sizeof text, "Old%u", fresh);
        ca_set_sheet(&ed, r.sheet, r.sheet == 1 ? NULL : text,
                     tc_rnd(tc_b->nsheets));
        break;
    case 4:
    case 5:
        r.r1 = (u16)(r.r0 + tc_rnd(3));
        r.c1 = (u8)(r.c0 + tc_rnd(2));
        gus_fmt(text, sizeof text, "=%s*2", range);
        (void)ca_array_type(&ed, &at, &r, text, NULL);
        break;
    case 6:
    case 7:
        no = ca_name_free_id(tc_b);
        gus_fmt(text, sizeof text, "name%u", no);
        ca_set_name(&ed, no, text, &r);
        gus_fmt(text, sizeof text, "=SUM(name%u)", no - tc_rnd(3));
        at.row = tc_rnd(20);
        (void)ca_type(&ed, &at, text, NULL);
        break;
    case 8:
        no = (u16)(1 + tc_rnd(tc_b->nnames + 1U));
        if (ca_name(tc_b, no) != NULL && ca_name(tc_b, no)->set)
            ca_set_name(&ed, no, NULL, tc_rnd(2) ? &r : NULL);
        break;
    case 9:
        no = ca_grant_take(tc_b, "chart");
        gus_fmt(text, sizeof text, "chart%u", no);
        gus_fmt(text + 20, 60, "range=%s type=line", range);
        ca_set_prop(&ed, r.sheet, text, text + 20);
        break;
    case 10:
        ca_set_prop(&ed, r.sheet, addressed[tc_rnd(3)],
                    tc_rnd(4) ? range : NULL);
        break;
    case 11:
        where(&r, 20, 8);
        ca_tool_key(range, "whatif", ca_tool_new(tc_b, at.sheet, "whatif"));
        text[0] = 0;
        ca_tool_range(tc_b, text, sizeof text, "in1", &r);
        ca_set_prop(&ed, at.sheet, range, text);
        break;
    default:
        gus_fmt(text, sizeof text, "%u", tc_rnd(5));
        ca_set_prop(&ed, k == 12 ? CA_BOOK : r.sheet, plain[tc_rnd(4)],
                    tc_rnd(4) ? text : NULL);
        break;
    }
    return ca_end(&ed);
}

/* One step of the editor or a few, or one taken back. *steps is how many,
 * negative for one taken back. 0: nothing has happened. */
static int step(DocOps *to, int *steps)
{
    u16 was;
    int k;

    grants();
    bare_to = to;
    doc_ops_free(&full);
    *steps = 0;
    if (tc_rnd(12) == 0) {
        recording = 2;
        if (doc_undo(tc_doc) == GE_OK)
            *steps = -1;
    } else {
        for (k = tc_rnd(4) ? 1 : 3; k > 0; k--) {
            recording = 1;
            was = to->n;
            if ((tc_rnd(3) ? change() : more()) != GE_OK) {
                /* ca_end has taken it back: all in one, which is no step */
                while (*steps > 0) {
                    recording = 0;
                    CHECK_EQ(doc_undo(tc_doc), GE_OK);
                    --*steps;
                }
                doc_ops_free(to);
                break;
            }
            *steps += to->n > was;
        }
    }
    recording = 0;
    return to->n > 0;
}

/* Converging is not enough: a tool that A has made has to look at the cells
 * that it was made for, wherever B's rows, columns and sheets took them. */
static struct { u8 sheet; u16 no; FmRange r; } tool[8];
static u16 ntools;

static int tool_at(u8 sheet, u16 no, FmRange *r)
{
    char key[16];
    const char *text;

    ca_tool_key(key, "whatif", no);
    text = ca_prop(tc_b, sheet, key);
    return text == NULL ? GE_NOTFOUND : ca_tool_get(tc_b, sheet, text, "in1", r);
}

/* Those with numbers of the last grant. */
static void tools_see(void)
{
    u8 sheet;
    u16 no;

    ntools = 0;
    for (sheet = 0; sheet < CA_SHEETS; sheet++)
        for (no = (u16)(20 * (fresh - 1)); ca_sheet(tc_b, sheet) != NULL &&
                 (no = ca_tool_next(tc_b, sheet, "whatif", no)) != 0; )
            if (ntools < GUS_COUNT(tool) &&
                tool_at(sheet, no, &tool[ntools].r) == GE_OK) {
                tool[ntools].sheet = sheet;
                tool[ntools++].no = no;
            }
}

/* After b and what a has become. 0: one of them looks elsewhere. */
static int tools_right(const DocOps *b)
{
    u8 *op = mem_palloc(DOC_OP_MAX), flags;
    FmAdjust adj;
    FmRange r;
    u16 i, k;
    int ok = 1, gone;

    for (k = 0; k < ntools; k++) {
        gone = 0;
        for (i = 0; i < b->n && !gone; i++) {
            (void)op_at(b, i, op, &flags);
            if ((op[0] & 7) == CO_SHEET && op[2] == 255)
                gone = 1;
            if ((op[0] & 7) != CO_SHIFT || op[1] != tool[k].r.sheet)
                continue;
            ca_shift_adjust(&adj, op[1], op[2], op[3], gus_get16(op + 4),
                            gus_get16(op + 6));
            gone = fm_range_adjust(&tool[k].r, &adj) == FM_ADJ_GONE;
        }
        if (!gone && (tool_at(tool[k].sheet, tool[k].no, &r) != GE_OK ||
                      !ca_range_same(&r, &tool[k].r)))
            ok = 0;
    }
    mem_pfree(op);
    return ok;
}

static void step_back(int steps)
{
    for (; steps > 0; steps--)
        CHECK_EQ(doc_undo(tc_doc), GE_OK);
    if (steps < 0)
        CHECK_EQ(doc_redo(tc_doc), GE_OK);
}

static void new_book(void)
{
    int i;

    if (tc_doc != NULL)
        tc_close();
    tc_new();
    fresh = 0;
    CHECK_EQ(doc_listen(tc_doc, heard, NULL), GE_OK);
    ca_begin(&ed, tc_doc);
    ca_set_sheet(&ed, 1, "Two", 1);
    CHECK_EQ(ca_end(&ed), GE_OK);
    grants();
    for (i = 0; i < 12; i++)
        (void)(tc_rnd(4) ? change() : more());
}

static u32 value_sum(void)
{
    tc_b->all = 1;
    tc_calc();
    return tc_sum(tc_b, TC_VALUES);
}

static void t_pairs(void)
{
    DocOps a, b, afull, done;
    DocXf with;
    u32 seed, s0, sa, sb, x, y, vx = 0;
    long i, good = 0, no = 0, same, bad = 0;
    int ua, ub, rc, values;

    memset(&a, 0, sizeof a);
    memset(&b, 0, sizeof b);
    memset(&afull, 0, sizeof afull);
    memset(&done, 0, sizeof done);
    memset(&with, 0, sizeof with);
    with.note = noted;
    for (i = 0; good + no < PAIRS && bad < 5; i++) {
        if (i % 40 == 0) {
            tc_seed = 1000 + (u32)i;
            new_book();
        }
        seed = tc_seed;
        errors = 0;
        lost[0] = 0;
        s0 = ca_checksum(tc_b);
        if (step(&a, &ua)) {
            sa = ca_checksum(tc_b);
            tools_see();
            step_back(ua);
            moved = 0;
            afull = full;
            memset(&full, 0, sizeof full);
            same = ca_checksum(tc_b) == s0;
            if (step(&b, &ub)) {
                sb = ca_checksum(tc_b);
                rc = doc_xf_lists(counted, &a, &b, &with);
                values = i % 8 == 0;
                if (rc == GE_OK) {
                    good++;
                    apply_list(&a, &done);
                    x = ca_checksum(tc_b);
                    if (!moved && ua > 0 && ub > 0)
                        CHECK(tools_right(&b));
                    if (values)
                        vx = value_sum();
                    unapply(&done);
                    same &= ca_checksum(tc_b) == sb;
                    doc_ops_free(&done);
                    step_back(ub);
                    same &= ca_checksum(tc_b) == s0;
                    apply_list(&afull, NULL);
                    same &= ca_checksum(tc_b) == sa;
                    apply_list(&b, &done);
                    y = ca_checksum(tc_b);
                    if (x != y || (values && value_sum() != vx))
                        same |= 2;
                    unapply(&done);
                    same &= ca_checksum(tc_b) == sa ? 3 : 2;
                    doc_ops_free(&done);
                    unapply(&afull);
                    same &= ca_checksum(tc_b) == s0 ? 3 : 2;
                    if (same != 1 || errors) {
                        bad++;
                        printf("pair %ld, seed %lu: same %ld, errors %ld\n", i,
                               (unsigned long)seed, same, errors);
                        CHECK(!"the two orders give the same");
                        new_book();
                    }
                } else {
                    no++;
                    CHECK_EQ(rc, DOC_XF_REFUSE);
                    step_back(ub);
                    same &= ca_checksum(tc_b) == s0;
                    CHECK(same);
                }
            }
        }
        doc_ops_free(&a);
        doc_ops_free(&b);
        doc_ops_free(&afull);
        doc_ops_free(&full);
        if (i % 4 == 3) {               /* something that stays */
            grants();
            (void)(tc_rnd(4) ? change() : more());
        }
    }
    tc_close();
#ifdef GUS_HOST
    printf("%ld pairs, %ld refused of %ld tried\n", good + no, no, i);
    for (ua = 1; ua < 8; ua++) {
        for (ub = 1; ub < 8; ub++)
            printf(" %8ld/%-6ld", met[ua][ub], refused[ua][ub]);
        printf("\n");
    }
#endif
}

/* ================= by hand ================= */

/* Changes one thing, within an undo step:
 *   A3=text  {A1:B2=formula  +3  -3:2  >C  <C:2     rows and columns in, out
 *   ~A1:B4 2103            sorts: the new order of the rows
 *   N rate B2:B5           N rate: not defined any more
 *   W C 12                 the width of a column
 *   P key value            a property of the sheet One; P key: removes it
 *   D Two                  T Two Zwei: another name   T New: a new one
 * A sheet may come first for rows and columns: +Two!3. */
static void edit(char *s)
{
    FmRange r;
    FmCell at;
    CaCol col;
    u16 perm[8], n;
    u8 sheet = 0;
    char *p = s + 1, *q;
    int id;

    if (*s == '{' || *s == '~') {
        q = strchr(s, *s == '{' ? '=' : ' ');
        *q = 0;
        tc_range(p, &r);
        at.sheet = r.sheet;
        at.row = r.r0;
        at.col = r.c0;
        if (*s == '{') {
            *q = '=';
            CHECK_EQ(ca_array_type(&ed, &at, &r, q, NULL), GE_OK);
            return;
        }
        for (n = 0; q[n + 1] != 0; n++)
            perm[n] = (u16)(q[n + 1] - '0');
        ca_permute(&ed, &r, perm, n);
        return;
    }
    if (strchr("+-<>", *s) != NULL) {
        if ((q = strchr(p, '!')) != NULL) {
            sheet = (u8)ca_sheet_find(tc_b, p, (u16)(q - p));
            p = q + 1;
        }
        q = strchr(p, ':');
        n = (u16)(q != NULL ? q[1] - '0' : 1);
        if (*s == '+' || *s == '-')
            ca_shift(&ed, sheet, 0, *s == '-', (u16)(atoi(p) - 1), n);
        else
            ca_shift(&ed, sheet, 1, *s == '<', (u16)(*p - 'A'), n);
        return;
    }
    if (s[1] != ' ') {
        q = strchr(s, '=');
        *q = 0;
        tc_at(s, &at);
        CHECK_EQ(ca_type(&ed, &at, q + 1, NULL), GE_OK);
        return;
    }
    p = s + 2;
    q = strchr(p, ' ');
    if (q != NULL)
        *q++ = 0;
    switch (*s) {
    case 'N':
        if (q != NULL)
            tc_range(q, &r);
        id = ca_name_find(tc_b, p, (u16)strlen(p));
        ca_set_name(&ed, id < 0 ? ca_name_free_id(tc_b) : (u16)id, p,
                    q != NULL ? &r : NULL);
        break;
    case 'W':
        memset(&col, 0, sizeof col);
        col.width = (u8)atoi(q);
        ca_col(&ed, 0, (u16)(*p - 'A'), &col);
        break;
    case 'P':
        ca_set_prop(&ed, 0, p, q);
        break;
    default:
        id = ca_sheet_find(tc_b, p, (u16)strlen(p));
        if (*s == 'D')
            ca_set_sheet(&ed, (u8)id, NULL, -1);
        else if (id < 0)
            ca_set_sheet(&ed, (u8)ca_sheet_free_id(tc_b), p, 1);
        else
            ca_set_sheet(&ed, (u8)id, q, ca_sheet_place(tc_b, (u8)id));
    }
}

/* Does what a text says: changes with | between them. */
static void edits(const char *s, DocOps *to)
{
    char buf[200], *p = buf, *q;

    grants();
    bare_to = to;
    recording = to != NULL;
    gus_strlcpy(buf, s, sizeof buf);
    ca_begin(&ed, tc_doc);
    do {
        q = strchr(p, '|');
        if (q != NULL)
            *q++ = 0;
        edit(p);
        p = q;
    } while (p != NULL);
    CHECK_EQ(ca_end(&ed), GE_OK);
    recording = 0;
}

/* The letters of operations; small: derived. */
static void letters(const DocOps *l, char *s)
{
    u8 *buf = mem_palloc(DOC_OP_MAX), flags;
    u16 i;

    for (i = 0; i < l->n; i++) {
        (void)op_at(l, i, buf, &flags);
        s[i] = (char)("?CSTNLOP"[buf[0] & 7] + (flags & DOC_DERIVED ? 32 : 0));
        if (i > 0)                      /* the first may have lost its own first */
            CHECK(flags & DOC_JOIN);
    }
    s[i] = 0;
    mem_pfree(buf);
}

/* The workbook `has`; A does `da`, then B does `db` without knowing of it. ops:
 * what the two become; or "refused". see: cells and what is in them after
 * both, in both orders. notes: as noted() writes them. */
static void pair(const char *has, const char *da, const char *db,
                 const char *ops, const char *see, const char *notes)
{
    DocOps a, b, afull, bfull, done;
    DocXf with;
    char buf[300], *p, *q;
    u32 s0, x = 0;
    int i, rc;

    memset(&a, 0, sizeof a);
    memset(&b, 0, sizeof b);
    memset(&done, 0, sizeof done);
    memset(&with, 0, sizeof with);
    with.note = noted;
    lost[0] = 0;
    errors = 0;
    fresh = 0;
    tc_new();
    CHECK_EQ(doc_listen(tc_doc, heard, NULL), GE_OK);
    ca_begin(&ed, tc_doc);
    ca_set_sheet(&ed, 0, "One", 0);
    ca_set_sheet(&ed, 1, "Two", 1);
    CHECK_EQ(ca_end(&ed), GE_OK);
    if (*has)
        edits(has, NULL);
    s0 = ca_checksum(tc_b);
    edits(da, &a);
    afull = full;
    memset(&full, 0, sizeof full);
    unapply(&afull);
    CHECK(ca_checksum(tc_b) == s0);
    edits(db, &b);
    bfull = full;
    memset(&full, 0, sizeof full);
    rc = doc_xf_lists(counted, &a, &b, &with);
    if (rc == GE_OK) {
        letters(&a, buf);
        strcat(buf, "|");
        letters(&b, buf + strlen(buf));
    }
    if (strcmp(rc == GE_OK ? buf : "refused", ops) != 0)
        printf("%s, %s, %s:\n", has, da, db);
    CHECK_STR(rc == GE_OK ? buf : rc == DOC_XF_REFUSE ? "refused" : "?", ops);
    for (i = 0; i < 2 && rc == GE_OK; i++) {
        if (i == 1) {
            unapply(&bfull);
            CHECK(ca_checksum(tc_b) == s0);
            apply_list(&afull, NULL);
        }
        apply_list(i ? &b : &a, &done);
        if (i == 0)
            x = ca_checksum(tc_b);
        else
            CHECK(ca_checksum(tc_b) == x);
        gus_strlcpy(buf, see, sizeof buf);
        for (p = buf; p != NULL && *p; p = q) {
            if ((q = strchr(p, '|')) != NULL)
                *q++ = 0;
            p[strcspn(p, "=")] = 0;
            CHECK_STR(tc_src(p), p + strlen(p) + 1);
        }
        unapply(&done);
        doc_ops_free(&done);
    }
    if (notes != NULL)
        CHECK_STR(lost, notes);
    if (errors) {
        printf("%s, %s, %s:\n", has, da, db);
        CHECK_EQ(errors, 0);
    }
    doc_ops_free(&a);
    doc_ops_free(&b);
    doc_ops_free(&afull);
    doc_ops_free(&bfull);
    tc_close();
}

static void t_cells(void)
{
    /* the later wins; the others stay. Cells: sheet, row, column, tag */
    pair("", "A1=1", "B1=2", "C|C", "A1=1|B1=2", "");
    pair("", "A1=1|C1=3", "A1=2", "C|C", "A1=2|C1=3", "a1:0.0.0.0.1=4");
    pair("", "A1=1", "A1=2", "|C", "A1=2", "a1:0.0.0.0.1=4");
    pair("", "A1=1", "A1=1", "|C", "A1=1", "");
    pair("", "A1=1", "Two!A1=2", "C|C", "A1=1|Two!A1=2", "");
    /* in another order, and more than once around */
    pair("", "A1=1|A5=5|A2=2|A4=4", "A4=14|A1=11|A2=12|B1=1", "C|C",
         "A1=11|A2=12|A4=14|A5=5|B1=1", NULL);
    /* an array keeps all its cells */
    pair("", "{A1:B2=C1:D2*2", "B2=5", "refused", "", NULL);
    pair("", "B2=5", "{A1:B2=C1:D2*2", "refused", "", NULL);
    pair("{A1:B2=C1:D2*2", "{A1:B2=C1:D2*3", "{A1:B2=C1:D2*4", "|C",
         "B2={=C1:D2*4}", NULL);
    pair("", "{A1:B2=C1:D2*2", "C3=5", "C|C", "C3=5", "");
}

static void t_shifts(void)
{
    /* rows in: cells behind move, formulas follow */
    pair("", "B7=7|B1=1", "+3", "C|S", "B8=7|B1=1", "");
    pair("", "+3", "B7=7|B1=1", "S|C", "B8=7|B1=1", "");
    pair("A5=5", "B7=A5|C1==A5+Two!A5", "+3", "C|S", "B8=A5|C1==A6+Two!A5", "");
    pair("", "Two!B7==One!A5+A5", "+3", "C|S", "Two!B7==One!A6+A5", "");
    /* out: what was written there is lost, and the shift finds it empty */
    pair("", "B7=7|B8=8", "-7", "C|cS", "B7=8", "a2:0.0.6.1.1=4");
    pair("", "-7", "B7=7|B8=8", "cS|C", "B7=8", "b2:0.0.6.1.1=4");
    pair("B7=1", "B7=7", "-7", "|CS", "B7=", NULL);
    /* an emptying needs none in front */
    pair("B7=1|B8=2", "B7=", "-7", "|CS", "B7=2", "");
    /* a formula that cannot be brought back is written in front */
    pair("", "C1==B7", "-7", "C|cS", "C1==#REF!", "");
    pair("", "B8192=1", "+3", "|cS", "B8192=", "a2:0.31.255.1.1=4");
    /* columns */
    pair("", "C7=7|A1==C7", ">B", "C|S", "D7=7|A1==D7", "");
    pair("", "C7=7|D7=8", "<C", "C|cS", "C7=8", "a2:0.0.6.2.1=4");
    /* arrays go along whole, or not at all */
    pair("", "{A5:B6=C5:D6*2", "+5", "C|S", "A7={=C6:D7*2}", "");
    pair("", "{A5:B6=C5:D6*2", "+6", "refused", "", NULL);
    pair("", "+6", "{A5:B6=C5:D6*2", "refused", "", NULL);
    pair("", "{A5:B6=C5:D6*2", "-6:3", "refused", "", NULL);
    pair("", "{A5:B6=C5:D6*2", "-4:2", "refused", "", NULL);
    pair("", "{A5:B6=C5:D6*2", "-5:2", "|cS", "A5=", NULL);
    pair("", "{A5:B6=C5:D6*2", "Two!A1=1|+Two!6", "C|CS", "Two!A1=1", "");
    pair("", "{A5:B6=C5:D6*2", ">B", "refused", "", NULL);
    /* two shifts */
    pair("", "+3", "+5", "refused", "", NULL);
    pair("", "+3", ">B", "refused", "", NULL);
    pair("A5=5|C1==A5+Two!A5", "+3", "-Two!2", "S|S", "C1==A6+Two!A4", "");
    /* columns and their widths */
    pair("", "W C 20|W A 10", ">B", "L|S", "", "");
    pair("", "W C 20|W A 10", "<C", "L|lS", "", "");
    pair("", "W C 20", "+1", "L|S", "", "");
}

static void t_others(void)
{
    /* sheets */
    pair("A1==Two!B1", "Two!A1=1|C1==Two!A1", "D Two", "C|cccT",
         "A1==#REF!|C1==#REF!", "a2:1.0.0.0.1=4");
    pair("", "D Two", "A1=1|Two!A1=1", "cT|C", "A1=1", "b2:1.0.0.0.1=4");
    pair("", "A1=1", "T Two Zwei", "C|T", "A1=1", "");
    pair("", "C1==Two!A1", "T Two Zwei", "C|T", "C1==Zwei!A1", "");
    pair("", "T Two Zwei", "T New", "refused", "", NULL);
    pair("", "+3", "D Two", "S|T", "", "");
    pair("", "+Two!3", "D Two", "refused", "", NULL);
    pair("", "N rate Two!A1:A3", "D Two", "N|Tn", "", NULL);
    pair("", "~Two!A1:A3 210", "D Two", "|T", "", "a3:1=0");
    /* names */
    pair("N rate B2:B5", "N rate B3", "N rate B4", "|N", "", NULL);
    pair("N rate B2:B5", "N rate B2:B9", "+3", "N|Sn", "", "");
    pair("N rate B2:B5", "+3", "N rate B2:B9", "Sn|N", "", "");
    pair("", "N rate B3|C1==rate", "-3", "NC|Sn", "C1==rate", NULL);
    pair("", "N rate B3", "+Two!1", "N|S", "", "");
    pair("", "N one A1", "N two B1", "N|N", "", "");
    /* columns */
    pair("", "W C 20|W A 10", "W C 30", "L|L", "", "");
    /* sorts: what was written goes along */
    pair("A1=1|A2=2|A3=3", "A1=9", "~A1:A3 210", "C|O", "A3=9|A1=3", "");
    pair("A1=1|A2=2|A3=3", "~A1:A3 210", "A1=9|B1=7", "O|C", "A3=9|B1=7", "");
    pair("A1=1", "B1==A1+1|B2==A2", "~A1:B3 201", "C|O", "B2==A2+1|B3==A3",
         "");
    pair("A9=1", "B9==A7", "~A7:B9 210", "C|O", "B7==A5", "");
    pair("A3=1", "B3==A1", "~A1:B3 210", "refused", "", NULL);
    pair("A1=1", "{B1:B2=A1:A2", "~A1:B3 210", "refused", "", NULL);
    pair("A1=1|A3=3", "~A1:A3 210", "~A3:B4 10", "refused", "", NULL);
    pair("A1=1|A3=3|A4=4", "~A1:A3 210", "~A4:B5 10", "O|O", "A5=4|A1=3", "");
    /* and rows: 1.6.3 has why even those far away are refused */
    pair("A1=1", "~A1:A3 210", "+9", "refused", "", NULL);
    pair("A1=1", "~A1:A3 210", "+Two!1", "refused", "", NULL);
    pair("B1=1|B3=3", "~B1:C3 210", ">A", "O|S", "C1=3", "");
    pair("B1=1|B3=3", "~B1:C3 210", ">D", "O|S", "B1=3", "");
    pair("C1=1|C3=3", "~C1:C3 210", "<A", "O|S", "B1=3", "");
    pair("B1=1|B3=3", "~B1:C3 210", ">C", "refused", "", NULL);
    pair("B1=1|B3=3", "~B1:C3 210", ">Two!A", "O|S", "B1=3", "");
    /* properties */
    pair("", "P header x", "P header y", "|P", "", NULL);
    pair("", "P header x", "P footer y", "P|P", "", "");
    pair("", "P header x", "+3", "P|S", "", "");
    pair("", "P print A1:B5", "+3", "refused", "", NULL);
    pair("", "P note4 x", "+3", "refused", "", NULL);
    pair("", "P note4 x", "+Two!3", "P|S", "", "");
    pair("", "P note4 x", "~A1:A3 210", "refused", "", NULL);
    /* what names cells of another sheet: no one can say here which one */
    pair("", "P cond4 a==Two!B7", "+Two!3", "refused", "", NULL);
    pair("", "+Two!3", "P cond4 a==Two!B7", "refused", "", NULL);
    pair("", "P whatif4 in1=Two!B7", ">Two!A", "refused", "", NULL);
    pair("", "P cond4 a==Two!B7", "T Two Zwei", "refused", "", NULL);
    pair("", "T Two Zwei", "P whatif4 in1=Two!B7", "refused", "", NULL);
    pair("", "P cond4 a==Two!B7", "D Two", "refused", "", NULL);
    /* nor what only follows from a shift */
    pair("P cond4 range=A1 op=gt a==Two!B7", "+Two!3", "T New", "refused", "",
         NULL);
    pair("P cond4 range=A1 op=gt a==Two!B7", "P cond4", "+Two!3", "P|S", "",
         NULL);
    pair("", "P cond4 a==Two!B7", "D One", "|pT", "", NULL);
    pair("", "P cond4 a==Two!B7", "~Two!A1:A3 210", "P|O", "", "");
    /* not these */
    pair("", "P cond4 a==B7", "+Two!3", "P|S", "", "");
    pair("", "P cond4 a==B7", "T Two Zwei", "P|T", "", "");
    pair("", "P note4 Wow!", "+Two!3", "P|S", "", "");
    pair("", "P chart4 title=Wow!", "T Two Zwei", "P|T", "", "");
    pair("", "P header Two!", "+Two!3", "P|S", "", "");
    pair("", "P header x", "~A1:A3 210", "P|O", "", "");
    pair("", "P header x|W C 20", "D One", "|plT", "",
         "a3:0=0");
}

/* What follows from a change loses against a change, whoever was first. */
static void t_ties(void)
{
    pair("P print A1:B5|N rate B2:B5", "N rate B4", "+3", "N|Snp", "", "");
    pair("N rate Two!B2:B5", "N rate Two!B2:B9", "D Two", "N|Tn", "", NULL);
    /* the formula that the deletion wrote anew does not come back */
    pair("B7=1|A1==B7", "A1=5", "-7", "C|CS", "A1=5", "");
    pair("B7=1|A1==B7", "-7", "A1=5", "CS|C", "A1=5", "");
}

static void t_wrong(void)
{
    static const u8 cells[] = { CO_CELLS | CO_BARE, 0, 0, 0, 0, 0, 0, 0 };
    static const u8 shift[] = { CO_SHIFT, 0, 0, 0, 0, 3, 0, 1 };
    static const u8 name[] = { CO_NAME | CO_BARE, 0, 1, 1, 1, 'n', 0, 0, 0, 0, 0,
                               0, 0 };
    static u8 source[] = { CO_CELLS | CO_BARE, 0, 0, 0, 0, 0, 0, CE_SOURCE, 0,
                           3, '=', 'A', '1' };
    u8 op[8], other[8], *work = mem_palloc(2 * 16 + 512);
    DocXf x;
    u16 i;

#ifdef GUS_FULL
    ca_func_add();              /* the version is that of all functions */
#endif
    memset(&x, 0, sizeof x);
    x.work = work;
    x.room = 2 * 16 + 512;
    memcpy(op, cells, 8);
    /* of another edition or version */
    CHECK_EQ(ca_transform(op, 8, 0, shift, 8, 0, &x), GE_VERSION);
    gus_put16(op + 2, fm_code_version());
    for (i = 0; i < 8; i++) {           /* nothing is emitted */
        if (i != 4)                     /* the header alone: below */
            CHECK_EQ(ca_transform(op, i, 0, op, 8, 0, &x), GE_FORMAT);
        CHECK_EQ(ca_transform(shift, i, 0, shift, 8, 0, &x), GE_FORMAT);
    }
    CHECK_EQ(ca_transform(op, 4, 0, op, 8, 0, &x), GE_FORMAT);
    op[0] = CO_CELLS;                   /* in full */
    CHECK_EQ(ca_transform(op, 8, 0, shift, 8, 0, &x), GE_FORMAT);
    memcpy(other, shift, 8);
    other[0] |= CO_REV;
    CHECK_EQ(ca_transform(other, 8, 0, shift, 8, 0, &x), GE_FORMAT);
    other[0] = CO_SHIFT;
    other[7] = 0;
    CHECK_EQ(ca_transform(other, 8, 0, shift, 8, 0, &x), GE_FORMAT);
    op[0] = CO_CELLS | CO_BARE;
    x.room = 300;
    CHECK_EQ(ca_transform(op, 8, 0, shift, 8, 0, &x), GE_TOOBIG);
    /* a formula that is not compiled yet */
    x.room = 2 * 16 + 512;
    gus_put16(source + 2, fm_code_version());
    other[7] = 1;
    CHECK_EQ(ca_transform(source, sizeof source, 0, other, 8, 0, &x),
             DOC_XF_REFUSE);
    CHECK_EQ(ca_transform(name, sizeof name, 0, source, sizeof source, 0, &x),
             DOC_XF_REFUSE);
    mem_pfree(work);
}

static void t_keys(void)
{
    static const char *const none[] = { "header", "footer", "page", "lines",
        "protect", "link", "freeze", "calc", "history" };
    static const char *const some[] = { "print", "titles", "filter", "chart1",
        "note2", "valid3", "cond4", "sift5", "group6", "cross7", "whatif8",
        "query9", "hide0", "fold3", "", "headers", "xyz" };
    u16 i;

    for (i = 0; i < GUS_COUNT(none); i++)
        CHECK(!ca_prop_addressed(none[i]));
    for (i = 0; i < GUS_COUNT(some); i++)
        CHECK(ca_prop_addressed(some[i]));
}

/* With a grant numbers come from it, each once; without one all is as it was. */
static void t_grants(void)
{
    FmRange r;

    tc_new();
    CHECK_EQ(ca_name_free_id(tc_b), 0);
    CHECK_EQ(ca_sheet_free_id(tc_b), 1);
    CHECK_EQ(ca_rule_new(tc_b, CR_NOTE, 0), 1);
    CHECK_EQ(ca_tool_new(tc_b, 0, "cross"), 1);
    CHECK_EQ(ca_grant(tc_b, "", 0, 0), GE_OK);
    CHECK_EQ(ca_name_free_id(tc_b), CA_NO_NUMBER);
    CHECK_EQ(ca_sheet_free_id(tc_b), -1);
    CHECK_EQ(ca_rule_new(tc_b, CR_NOTE, 0), CA_NO_NUMBER);
    CHECK_EQ(ca_tool_new(tc_b, 0, "cross"), CA_NO_NUMBER);
    tc_range("A1:B2", &r);
    ca_begin(&ed, tc_doc);
    ca_set_name(&ed, ca_name_free_id(tc_b), "x", &r);
    CHECK_EQ(ca_end(&ed), CA_RC_NO_NUMBER);
    ca_begin(&ed, tc_doc);
    ca_rule_put(&ed, CR_COND, 0, ca_rule_new(tc_b, CR_COND, 0), "x");
    CHECK_EQ(ca_end(&ed), CA_RC_NO_NUMBER);
    CHECK_EQ(ca_grant(tc_b, "note", 17, 2), GE_OK);
    CHECK_EQ(ca_grant(tc_b, "note", 40, 1), GE_OK);
    CHECK_EQ(ca_grant(tc_b, CA_GRANT_NAME, 33, 4), GE_OK);
    CHECK_EQ(ca_grant(tc_b, CA_GRANT_SHEET, 9, 1), GE_OK);
    CHECK_EQ(ca_grant(tc_b, "query", 0xFFFE, 2), GE_RANGE);
    CHECK_EQ(ca_grant(tc_b, "much too long", 1, 2), GE_RANGE);
    CHECK_EQ(ca_grant_left(tc_b, "note"), 3);
    CHECK_EQ(ca_rule_new(tc_b, CR_NOTE, 0), 17);
    CHECK_EQ(ca_rule_new(tc_b, CR_NOTE, 0), 18);
    CHECK_EQ(ca_grant_left(tc_b, "note"), 1);
    CHECK_EQ(ca_rule_new(tc_b, CR_NOTE, 0), 40);
    CHECK_EQ(ca_rule_new(tc_b, CR_NOTE, 0), CA_NO_NUMBER);
    CHECK_EQ(ca_sheet_free_id(tc_b), 9);
    CHECK_EQ(ca_sheet_free_id(tc_b), -1);
    /* the names before it are there, and not defined */
    ca_begin(&ed, tc_doc);
    ca_set_name(&ed, ca_name_free_id(tc_b), "x", &r);
    CHECK_EQ(ca_end(&ed), GE_OK);
    CHECK_EQ(tc_b->nnames, 34);
    CHECK(ca_name(tc_b, 33)->set && !ca_name(tc_b, 32)->set);
    tc_type("D1", "=SUM(x)");
    CHECK_STR(tc_src("D1"), "=SUM(x)");
    tc_calc();
    CHECK_STR(tc_val("D1"), "0");
    ca_grant_end(tc_b);
    CHECK_EQ(ca_name_free_id(tc_b), 34);
    CHECK_EQ(ca_rule_new(tc_b, CR_NOTE, 0), 1);
    tc_close();                         /* and with grants in hand: pair() */
}

/* What the checksum sees, and what it does not. */
static void t_checksum(void)
{
    static const char *const changes[] = {
        "A1=2", "A1=1.5", "B9=x", "C1==A1+2", "W C 9", "N rate A2:A3",
        "N rate", "P header y", "P header", "T Two Zwei", "T New", "+1", ">A",
        "~A1:C2 10"
    };
    u32 s, t[GUS_COUNT(changes)];
    u16 i, k;
    CaBook *b;

    tc_new();
    ca_begin(&ed, tc_doc);
    ca_set_sheet(&ed, 1, "Two", 1);
    CHECK_EQ(ca_end(&ed), GE_OK);
    edits("A1=1|C1==A1+1|N rate A1:A3|P header x|P footer z|W B 20", NULL);
    s = ca_checksum(tc_b);
    tc_calc();                          /* the results are not in it */
    CHECK(ca_checksum(tc_b) == s);
    edits("P header q", NULL);          /* nor is the order of properties */
    edits("P footer", NULL);
    edits("P header x|P footer z", NULL);
    CHECK(ca_checksum(tc_b) == s);
    b = tc_copy(tc_b, 0);
    CHECK(b != NULL && ca_checksum(b) == s);
    ca_book_free(b);
    for (i = 0; i < GUS_COUNT(changes); i++) {
        edits(changes[i], NULL);
        t[i] = ca_checksum(tc_b);
        CHECK(t[i] != s);
        for (k = 0; k < i; k++)
            CHECK(t[k] != t[i]);
        CHECK_EQ(doc_undo(tc_doc), GE_OK);
        CHECK(ca_checksum(tc_b) == s);
    }
    tc_close();
}

int main(void)
{
    setvbuf(stdout, NULL, _IOLBF, 1024);
    CHECK_EQ(mem_init(260000UL, 160000UL, 0), GE_OK);
    GT_RUN(t_keys);
    GT_RUN(t_wrong);
    GT_RUN(t_grants);
    GT_RUN(t_checksum);
    GT_RUN(t_cells);
    GT_RUN(t_shifts);
    GT_RUN(t_others);
    GT_RUN(t_ties);
    GT_RUN(t_pairs);
    doc_ops_free(&full);
    CHECK_EQ(mem_check(), GE_OK);
    CHECK_EQ((long)mem_used(), 0L);
    mem_shutdown();
    return GT_END();
}
