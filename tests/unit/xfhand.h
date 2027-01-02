/* xfhand.h -- the sessions of the conformance suite that are written by hand, in
 * short scripts (docs/phase3/transform.md, 7.3); a part of xfrec.c. Who adds one
 * says what everybody has to have at the end: that is checked here, and the file
 * that t_xfconf plays gets the checksum of it.
 *
 * A script is the changes of one person, separated by `;`, each one undo step; with
 * `+` in front it belongs to the one before. `_` is a blank in a text, `-` alone
 * nothing. What they say is at text_do(), calc_do() and rec_do(). What is wanted is
 * a list, too: text_has(), calc_has(), rec_has(). */

enum { WRITE, CALC, RECORDS };

/* ================= what happens ================= */

static void h_send(int c)
{
    line("s %d", c + 1);
    doc_link_send(xf_c[c].d);
}

static void h_serve(int c, int how)
{
    line("d %d%s", c + 1, how == SES_HOW_AGAIN ? " again" :
         how == SES_HOW_ROLE ? " role" : "");
    ses_serve(c, how);
    ses.nsaid = 0;
}

static void h_take(int c, int how)
{
    line("r %d%s", c + 1, how == SES_HOW_AGAIN ? " again" : "");
    ses_take(c, how);
    ses.nsaid = 0;
}

static void h_undo(int c, int redo)
{
    line("%c %d", redo ? 'y' : 'u', c + 1);
    ses_undo(c, redo);
    ses.nsaid = 0;
}

static void h_lose(int c)
{
    line("v %d", c + 1);
    ses_lose(c);
}

static void h_mend(int c)
{
    line("m %d", c + 1);
    xf_mend(c);
}

static void h_anew(int c)
{
    line("a %d", c + 1);
    ses_anew(c);
    ses.nsaid = 0;
}

static void h_save(int c, int as)
{
    line("f %d%s", c + 1, as ? " as" : "");
    ses_save(c, as);
}

static void h_grant(int c, const char *what, u32 first, u32 last)
{
    line("grant %d %s %ld %ld", c + 1, what, (long)first, (long)last);
    CHECK_EQ(ses_grant(c, what, first, last), GE_OK);
}

static void h_left(int c, const char *what, u32 n)
{
    line("left %d %s %ld", c + 1, what, (long)n);
    CHECK_EQ(ses_left(c, what), n);
}

/* ================= scripts ================= */

static char word[6][1200];
static int nwords;

/* The words of the next part of a script, without its `+`. */
static const char *next_part(const char *s, int *joined)
{
    int n = 0;

    while (*s == ' ')
        s++;
    *joined = *s == '+';
    s += *joined;
    for (nwords = 0; *s != '\0' && *s != ';' && nwords < 6; nwords++) {
        for (n = 0; *s != '\0' && *s != ' ' && *s != ';'; s++)
            word[nwords][n++] = (char)(*s == '_' ? ' ' : *s);
        word[nwords][n] = '\0';
        while (*s == ' ')
            s++;
    }
    for (n = nwords; n < 6; n++)
        word[n][0] = '\0';
    return *s == ';' ? s + 1 : s;
}

static u16 dec(int i)
{
    return (u16)strtoul(word[i], NULL, 10);
}

static u16 hx(int i)
{
    return (u16)strtoul(word[i], NULL, 16);
}

static const char *or_none(int i)
{
    return strcmp(word[i], "-") == 0 ? "" : word[i];
}

/* i POS TEXT        puts in; `|` is the end of a paragraph
 * j POS TEXT        the same with the look of suggested text, without claiming it
 * d POS N           deletes
 * a POS N MASK VAL  the look of characters, p of paragraphs, both in hex
 * y POS N NAME      the style of paragraphs
 * P KEY VALUE       a property
 * C ID FROM TO TEXT a comment; A ID PARENT TEXT an answer; T ID TEXT another text;
 * K ID FROM TO      another place; X ID resolved; R ID removed
 * gi POS TEXT, gd POS N, gb POS N   suggests to insert, delete, make bold
 * gy ID, gn ID      accepts, rejects */
static int text_do(Doc *d, int who, int flags)
{
    static u8 o[DOC_OP_MAX];
    TxDoc *t = (TxDoc *)doc_model(d);
    const char *k = word[0], *s;
    TxComment c;
    TxSug sug;
    Emit e;
    u32 end;
    u16 n = 0, len, attr;

    memset(&c, 0, sizeof c);
    memset(&sug, 0, sizeof sug);
    e.d = d;
    e.join = (u8)flags;
    sug.d = t;
    sug.emit = emit;
    sug.ctx = &e;
    sug.author = xf_name[who];
    sug.time = 1000;
    if (strchr("TKXR", k[0]) != NULL && tx_cmt_find(t, dec(1)) >= 0)
        (void)tx_cmt_get(t, tx_cmt_find(t, dec(1)), &c);
    switch (k[0]) {
    case 'i':
    case 'j':
        n = tx_op_add_retain(o, 0, sizeof o, dec(1));
        if (dec(1) == 0)
            n = 0;
        attr = k[0] == 'j' ? TXA_SUG_INS : 0;
        for (s = word[2]; *s != '\0'; s += len) {
            len = (u16)strcspn(s, "|");
            if (len > 0)
                n = tx_op_add_insert(o, n, sizeof o, (const u8 *)s, len, attr);
            else
                n = tx_op_add_insert(o, n, sizeof o, (const u8 *)"\n", len = 1,
                                     (u16)(attr ? TXP_SUG_INS : 0));
        }
        break;
    case 'd':
        n = tx_op_delete(o, sizeof o, dec(1), dec(2));
        break;
    case 'a':
        n = tx_op_attr(o, sizeof o, dec(1), dec(2), hx(3), hx(4));
        break;
    case 'p':
        n = tx_op_pattr(o, sizeof o, dec(1), dec(2), hx(3), hx(4));
        break;
    case 'y':
        len = (u16)rx_style(t, word[3], 1);
        n = tx_op_pattr(o, sizeof o, dec(1), dec(2), TXP_STYLE, len);
        break;
    case 'P':
        n = tx_op_prop(o, sizeof o, word[1], or_none(2));
        break;
    case 'C':
    case 'A':
        c.id = dec(1);
        c.author = xf_name[who];
        c.time = 7;
        if (k[0] == 'C') {
            c.from = dec(2);
            c.to = dec(3);
            c.text = word[4];
        } else {
            c.parent = dec(2);
            c.text = word[3];
        }
        n = tx_op_cmt(o, sizeof o, &c);
        break;
    case 'T':
    case 'X':
    case 'R':
        if (k[0] == 'X')
            c.flags |= TXC_DONE;
        else
            c.text = k[0] == 'T' ? word[2] : NULL;
        n = tx_op_cmt(o, sizeof o, &c);
        break;
    case 'K':
        n = tx_op_add_anchor(o, 0, sizeof o, dec(1), dec(2), dec(3));
        break;
    case 'g':
        if (k[1] == 'i') {
            len = (u16)strlen(word[2]);
            n = tx_op_insert(o, sizeof o, dec(1), (const u8 *)word[2], len,
                             TXA_SUG_INS);
            n = tx_sug_claim(&sug, o, n, sizeof o, dec(1), len);
            break;
        }
        return k[1] == 'd' ? tx_sug_delete(&sug, dec(1), dec(1) + dec(2), &end)
            : k[1] == 'b' ? tx_sug_format(&sug, dec(1), dec(1) + dec(2),
                                          TXA_BOLD, TXA_BOLD, 0)
            : tx_sug_settle(&sug, dec(1), k[1] == 'y', 1);
    }
    return n == 0 ? GE_RANGE : doc_apply(d, o, n, flags);
}

/* All parts of a script are one step.
 * t CELL TEXT       types
 * r+ SHEET AT N     rows in, r- out; c+ and c- columns (all from 0)
 * s RANGE           sorts: the last row comes first
 * N NUMBER NAME RANGE   a name; the range `-`: without one; NAME `-`: no more
 * S NUMBER NAME PLACE   a sheet; NAME `-`: no more
 * W SHEET COLUMN WIDTH
 * P SHEET KEY VALUE     a property; SHEET 255: of the workbook
 * a RANGE FORMULA   an array formula
 * m RANGE CELL      moves cells */
static int calc_do(Doc *d, int who, int flags)
{
    const char *k = word[0];
    FmRange r;
    FmCell at;
    CaCol col;
    u16 perm[40], i, rows;

    memset(&r, 0, sizeof r);
    if (strchr("tsam", k[0]) != NULL)
        CHECK_EQ(ca_range_parse(tc_b, word[1], tc_b->order[0], &r), GE_OK);
    at.sheet = r.sheet;
    at.row = r.r0;
    at.col = r.c0;
    switch (k[0]) {
    case 't':
        (void)ca_type(&ed, &at, or_none(2), NULL);
        break;
    case 'r':
    case 'c':
        ca_shift(&ed, (u8)dec(1), k[0] == 'c', k[1] == '-', dec(2), dec(3));
        break;
    case 's':
        rows = (u16)(r.r1 - r.r0 + 1);
        for (i = 0; i < rows; i++)
            perm[i] = (u16)((i + rows - 1) % rows);
        ca_permute(&ed, &r, perm, rows);
        break;
    case 'N':
        if (strcmp(word[3], "-") != 0)
            CHECK_EQ(ca_range_parse(tc_b, word[3], tc_b->order[0], &r), GE_OK);
        ca_set_name(&ed, dec(1), strcmp(word[2], "-") != 0 ? word[2] : NULL,
                    strcmp(word[3], "-") != 0 ? &r : NULL);
        break;
    case 'S':
        ca_set_sheet(&ed, (u8)dec(1), strcmp(word[2], "-") ? word[2] : NULL,
                     strcmp(word[2], "-") ? dec(3) : -1);
        break;
    case 'W':
        memset(&col, 0, sizeof col);
        col.width = (u8)dec(3);
        ca_col(&ed, (u8)dec(1), dec(2), &col);
        break;
    case 'P':
        ca_set_prop(&ed, (u8)dec(1), word[2],
                    strcmp(word[3], "-") ? word[3] : NULL);
        break;
    case 'a':
        (void)ca_array_type(&ed, &at, &r, word[2], NULL);
        break;
    case 'm':
        CHECK_EQ(ca_range_parse(tc_b, word[2], tc_b->order[0], &r), GE_OK);
        at.sheet = r.sheet;
        at.row = r.r0;
        at.col = r.c0;
        CHECK_EQ(ca_range_parse(tc_b, word[1], tc_b->order[0], &r), GE_OK);
        ca_move(&ed, &r, &at);
        break;
    default:
        return GE_UNSUPPORTED;
    }
    return GE_OK;
}

/* A NAME            a new record
 * s ID FIELD VALUE  sets a field (number from 0)
 * l ID FIELD N      a text of N letters there
 * D ID              deletes
 * P KEY VALUE       a header line
 * f DEFINITION      one more field
 * F FIELD DEFINITION
 * B N               adds N records in one piece */
static int rec_do(Doc *d, int who, int flags)
{
    static char big[REC_TEXT_MAX + 1];
    RecBulk *b;
    RecDraft *r;
    u32 id;
    u16 i;
    int rc;

    switch (word[0][0]) {
    case 'A':
        (void)tr_add(d, word[1], "", 1, flags);
        return GE_OK;
    case 's':
        return rec_set(d, dec(1), dec(2), or_none(3), flags);
    case 'l':
        memset(big, 'a' + who, dec(3));
        big[dec(3)] = '\0';
        return rec_set(d, dec(1), dec(2), big, flags);
    case 'D':
        return rec_delete(d, dec(1), flags);
    case 'P':
        return rec_prop_set(d, word[1], or_none(2), flags);
    case 'f':
        return rec_field_add(d, word[1], flags);
    case 'F':
        return rec_field_change(d, dec(1), word[2], flags);
    case 'B':
        rc = rec_draft_new(&r, rec_of(d), REC_NONE);
        if (rc != GE_OK)
            return rc;
        rc = rec_bulk_new(&b, d);
        for (i = 0; i < dec(1) && rc == GE_OK; i++) {
            (void)rec_draft_set(r, F_NAME, "many");
            rc = rec_bulk_add(b, r, 0, &id);
        }
        if (rc == GE_OK)
            rc = rec_bulk_flush(b);
        rec_bulk_free(b);
        rec_draft_free(r);
        return rc;
    }
    return GE_UNSUPPORTED;
}

/* Client c does what the script says. Returns the error of the first part that
 * fails; what it has begun is taken back by the editor. */
static int script(int c, const char *s)
{
    Doc *d = xf_c[c].d;
    int rc = GE_OK, joined;

    if (xf == &ses_types[CALC]) {
        tc_doc = d;
        tc_b = (CaBook *)doc_model(d);
        ca_begin(&ed, d);
    }
    while (*s != '\0' && rc == GE_OK) {
        s = next_part(s, &joined);
        if (!joined)
            doc_undo_break(d);
        rc = xf == &ses_types[CALC] ? calc_do(d, c, joined)
            : xf == &ses_types[WRITE] ? text_do(d, c, joined ? DOC_JOIN : 0)
            : rec_do(d, c, joined ? DOC_JOIN : 0);
    }
    if (xf == &ses_types[CALC])
        rc = ca_end(&ed) != GE_OK || rc != GE_OK ? GE_RANGE : GE_OK;
    return rc;
}

static void does(int c, const char *s)
{
    if (script(c, s) != GE_OK) {
        printf("%s: %d cannot do %s\n", ses.name, c + 1, s);
        gt_fails++;
    }
}

/* ================= what is wanted ================= */

/* The parts of a list are `NAME=VALUE`; `NAME=` is nothing there. For a text NAME is
 * `text`, `%KEY`, `#ID` (a comment: FROM-TO:TEXT) or `@POS` (attributes in hex) or `^POS` (the style of the
 * paragraph that ends there). */
static void text_has(Doc *d, const char *name, char *got)
{
    const TxDoc *t = (const TxDoc *)doc_model(d);
    TxComment c;
    const char *v;
    u32 i;
    int k;

    if (name[0] == '%') {
        v = tx_prop_get(t, name + 1);
        strcpy(got, v != NULL ? v : "");
    } else if (name[0] == '#') {
        k = tx_cmt_find(t, (u16)atoi(name + 1));
        if (k >= 0 && tx_cmt_get(t, k, &c) == GE_OK)
            sprintf(got, "%ld-%ld:%s", (long)c.from, (long)c.to, c.text);
    } else if (name[0] == '@') {
        sprintf(got, "%x", tx_attr(t->text, (u32)atol(name + 1)));
    } else if (name[0] == '^') {
        strcpy(got, tx_style_name(t, tx_attr(t->text, (u32)atol(name + 1)) &
                                     TXP_STYLE));
    } else {
        for (i = 0; i + 1 < tx_len(t->text); i++) {
            k = tx_char(t->text, i);
            got[i] = (char)(k == '\n' ? '|' : k == ' ' ? '_' : k);
        }
        got[i] = '\0';
    }
}

/* A cell (what one would edit), `%SHEET.KEY`, `name NUMBER`, `width SHEET.COLUMN` or
 * `sheets`. */
static void calc_has(Doc *d, const char *name, char *got)
{
    CaBook *b = (CaBook *)doc_model(d);
    const char *v;
    u16 i;

    tc_doc = d;
    tc_b = b;
    if (name[0] == '%') {
        i = (u16)atoi(name + 1);
        v = ca_prop(b, (u8)i, strchr(name, '.') + 1);
        strcpy(got, v != NULL ? v : "");
    } else if (strncmp(name, "name", 4) == 0) {
        i = (u16)atoi(name + 4);
        if (ca_name(b, i) != NULL && ca_name(b, i)->set)
            (void)ca_range_text(b, &ca_name(b, i)->r, 0, 0, got, 40);
    } else if (strncmp(name, "width", 5) == 0) {
        sprintf(got, "%u", ca_col_width(ca_sheet(b, (u8)atoi(name + 5)),
                                        (u16)atoi(strchr(name, '.') + 1)));
    } else if (strcmp(name, "sheets") == 0) {
        for (i = 0; i < b->nsheets; i++) {
            strcat(got, i > 0 ? "," : "");
            strcat(got, ca_sheet(b, b->order[i])->name);
        }
    } else {
        strcpy(got, tc_src(name));
    }
}

/* `ID.FIELD`, `ID` (the same as its field 0), `%KEY`, `fields` or `records`. */
static void rec_has(Doc *d, const char *name, char *got)
{
    RecSet *s = rec_of(d);
    const char *p = strchr(name, '.');
    RecNo no;

    if (name[0] == '%') {
        rec_prop(s, name + 1, got, 100);
    } else if (strcmp(name, "fields") == 0) {
        sprintf(got, "%d", rec_field_count(s));
    } else if (strcmp(name, "records") == 0) {
        sprintf(got, "%u", rec_count(s));
    } else {
        no = rec_find(s, (u32)atol(name));
        if (no != REC_NONE)
            rec_get(s, no, p != NULL ? atoi(p + 1) : 0, got, 1000);
    }
}

static void wants(const char *list)
{
    static char got[30000];
    char name[30], want[1200];
    const char *p = list;
    size_t n;
    int c;

    while (*p != '\0') {
        n = strcspn(p, "=");
        memcpy(name, p, n);
        name[n] = '\0';
        p += n + 1;
        n = strcspn(p, ";");
        memcpy(want, p, n);
        want[n] = '\0';
        p += n + (p[n] == ';');
        for (c = -1; c < xf_n; c++) {
            Doc *d = c < 0 ? xf_d : xf_c[c].d;

            memset(got, 0, 100);
            if (xf == &ses_types[WRITE])
                text_has(d, name, got);
            else if (xf == &ses_types[CALC])
                calc_has(d, name, got);
            else
                rec_has(d, name, got);
            gt_checks++;
            if (strcmp(got, want) != 0) {
                printf("%s: %s is %s and not %s, at %d\n", ses.name, name, got,
                       want, c + 1);
                gt_fails++;
                break;
            }
        }
    }
}

/* All is delivered; everybody has this. */
static void h_quiet(const char *list)
{
    line("q");
    ses_quiet();
    line("= ?");
    (void)ses_same();
    ses.nsaid = 0;
    if (xf_bad) {
        gt_fails++;
        return;
    }
    wants(list);
}

static void h_told(int c, int notes, int backs)
{
    line("n %d ?", c + 1);
    line("x %d ?", c + 1);
    if (xf_c[c].told[DOC_L_NOTE] != notes || xf_c[c].told[DOC_L_BACK] != backs) {
        printf("%s: %d was told of %d notes and %d times taken back\n", ses.name,
               c + 1, xf_c[c].told[DOC_L_NOTE], xf_c[c].told[DOC_L_BACK]);
        gt_fails++;
    }
}

static void h_open(const char *name, int type, int clients, const char *what)
{
    static char keep[40];

    strcpy(keep, name);
    ses.base = ses.end = NULL;
    if (start_file(keep, what, ses_types[type].name, clients))
        ses_open(keep, type, clients);
}

static void h_close(void)
{
    ses_close();
    if (out != NULL)
        fclose(out);
    out = NULL;
}

/* ================= two changes at the same moment =================
 * ann and bob have what `first` makes, ann does a and bob b; first hers is the
 * earlier, then, with everybody beginning anew, his. Then each takes back what he
 * did. Two of these in one session for each row of the tables 1.5.2 to 1.7.2. */
typedef struct Pair {
    const char *name;
    u8 type;
    const char *what;
    const char *first, *a, *b;
    const char *ann, *bob;      /* what there is if ann, if bob was the earlier */
    const char *told;           /* how often, if ann was the earlier: notes of ann, of
                                 * bob, work taken back of ann, of bob; then the same
                                 * if bob was */
} Pair;

static const Pair pairs[] = {
    /* ---- 1.5.2 ---- */
    { "ins-ins", WRITE, "Two insert at the same place: the earlier one's text "
      "stands first", "i 0 abcdef", "i 3 ANN", "i 3 bob",
      "text=abcANNbobdef", "text=abcbobANNdef", "0000" "0000" },
    { "ins-join", WRITE, "The exception to that: what joins a suggestion in front of "
      "the place stands first though it is the later", "i 0 abcd;gi 2 XY",
      "i 4 N", "j 4 J", "text=abXYJNcd;#10=2-5:", "text=abXYJNcd;#10=2-5:",
      "0000" "0000" },
    { "ins-del", WRITE, "Text typed into what the other deletes stays",
      "i 0 abcdef", "i 3 ANN", "d 1 4", "text=aANNf", "text=aANNf",
      "0000" "0000" },
    { "del-del", WRITE, "What both delete goes once", "i 0 abcdef", "d 1 3",
      "d 2 3", "text=af", "text=af", "0000" "0000" },
    { "ins-look", WRITE, "New text inside of what the other makes bold is not",
      "i 0 abcdef", "i 3 ANN", "a 0 6 1 1", "text=abcANNdef;@2=1;@3=0;@6=1",
      "text=abcANNdef;@2=1;@3=0;@6=1", "0000" "0000" },
    { "del-look", WRITE, "Deleted while the other makes it bold", "i 0 abcdef",
      "d 2 2", "a 1 4 1 1", "text=abef;@0=0;@1=1;@2=1;@3=0",
      "text=abef;@0=0;@1=1;@2=1;@3=0", "0000" "0000" },
    { "look-look", WRITE, "Two change the look: the later wins the bits that both "
      "set, the others stay", "i 0 abcdef", "a 0 4 3 3", "a 2 4 1 0",
      "@1=3;@2=2;@4=0", "@1=3;@2=3;@4=0", "0000" "0000" },
    { "par-par", WRITE, "Two give a paragraph another style: the later wins; the "
      "numbers of the styles differ", "i 0 ab|cd|", "y 0 3 mine",
      "y 0 6 his;+p 0 3 300 200", "^2=his;^5=his", "^2=mine;^5=his", "0000" "0000" },
    { "par-del", WRITE, "The end of a paragraph goes while the other centers it",
      "i 0 ab|cd|", "p 0 3 300 200", "d 2 1", "text=abcd|;@4=0",
      "text=abcd|;@4=0", "0000" "0000" },
    /* ---- 1.5.3, 1.5.4 ---- */
    { "prop-prop", WRITE, "Two set a property of the document: the later wins and the "
      "other is told", "i 0 a", "P title red", "P title blue", "%title=blue",
      "%title=red", "1000" "0100" },
    { "cmt-cmt", WRITE, "Two write the text of a comment: the later wins",
      "i 0 abcdef;C 5 1 3 first", "T 5 anns", "T 5 bobs", "#5=1-3:bobs",
      "#5=1-3:anns", "1000" "0100" },
    { "cmt-place", WRITE, "One writes the text of a comment, the other moves it",
      "i 0 abcdef;C 5 1 3 first", "T 5 anns", "K 5 3 5", "#5=3-5:anns",
      "#5=1-3:anns", "0000" "0000" },
    { "place-place", WRITE, "Two move a comment: the later wins",
      "i 0 abcdef;C 5 1 3 first", "K 5 0 2", "K 5 3 5", "#5=3-5:first",
      "#5=0-2:first", "0000" "0000" },
    { "cmt-gone", WRITE, "A comment is taken out while the other writes its text: "
      "if that is the later it is there again", "i 0 abcdef;C 5 1 3 first",
      "R 5", "T 5 bobs", "#5=1-3:bobs", "#5=", "0000" "0000" },
    { "cmt-del", WRITE, "The text under a comment is deleted while the other types at "
      "its end", "i 0 abcdef;C 5 1 4 first", "d 2 3", "i 4 X",
      "text=abXf;#5=1-2:first", "text=abXf;#5=1-2:first", "0000" "0000" },
    { "sug-del", WRITE, "A suggested insertion is accepted while the other adds to it",
      "i 0 abcd;gi 2 XY", "gy 10", "j 3 J", "text=abXJYcd", "text=abXJYcd",
      "0000" "0000" },
    { "sug-sug", WRITE, "One suggests to delete what the other suggests to make bold",
      "i 0 abcdef", "gd 1 3", "gb 2 3", "text=abcdef", "text=abcdef",
      "0000" "0000" },
    /* ---- 1.6.3 ---- */
    { "cell-cell", CALC, "Two write a cell: the later wins; the other cells stay",
      "t A1 1", "t B2 5;t B3 6", "t B2 7;t C2 8", "B2=7;B3=6;C2=8",
      "B2=5;B3=6;C2=8", "1000" "0100" },
    { "cell-rows", CALC, "A formula is typed while rows are put in above it",
      "t A1 1;t A4 4;t B5 =A4", "t B4 =A4+A1;t C1 x", "r+ 0 2 2",
      "B6==A6+A1;B7==A6;B4=;C1=x", "B6==A6+A1;B7==A6;B4=;C1=x",
      "0000" "0000" },
    { "cell-rowgone", CALC, "A cell is written in a row that the other deletes",
      "t A3 3;t A5 =A3", "t B3 new;t B5 z", "r- 0 2 1", "B3=;B4=z;A4==#REF!",
      "B3=;B4=z;A4==#REF!", "1000" "1000" },
    { "cell-cols", CALC, "A cell of another sheet refers to columns that move",
      "S 1 Two 1;t C1 3", "t Two!A1 =Sheet1!C1", "c+ 0 1 1",
      "Two!A1==Sheet1!D1", "Two!A1==Sheet1!D1", "0000" "0000" },
    { "cell-sheet", CALC, "A cell is written on a sheet that the other deletes",
      "S 1 Two 1;t Two!A1 1", "t Two!B1 2;t A1 =Two!A1", "S 1 - 0",
      "sheets=Sheet1;A1==#REF!", "sheets=Sheet1;A1==#REF!", "1000" "1000" },
    { "cell-sort", CALC, "A cell is written in rows that the other sorts: it goes with "
      "its row", "t A1 1;t A2 2;t A3 3", "t B3 x", "s A1:B3", "A1=3;B1=x",
      "A1=3;B1=x", "0000" "0000" },
    { "array-cell", CALC, "An array formula and a cell inside of it: refused",
      "t A1 1;t A2 2", "a B1:B2 =A1:A2*2", "t B2 5", "B1={=A1:A2*2}", "B2=5;B1=",
      "0001" "0010" },
    { "rows-rows", CALC, "Two change the rows of a sheet: the later is refused",
      "t A3 3", "r+ 0 0 1", "r- 0 1 1", "A4=3", "A2=3", "0001" "0010" },
    { "rows-sort", CALC, "Rows are put in while the other sorts: refused",
      "t A1 1;t A2 2;t A3 3", "r+ 0 1 1", "s A1:A3", "A1=1;A2=;A4=3", "A1=3;A2=1",
      "0001" "0010" },
    { "rows-two", CALC, "Rows of two sheets go together",
      "S 1 Two 1;t A1 =Two!A3;t Two!A3 =A2", "r+ 0 0 1", "r+ 1 0 1",
      "A2==Two!A4;Two!A4==A3", "A2==Two!A4;Two!A4==A3",
      "0000" "0000" },
    { "name-rows", CALC, "A name gets a range while rows are put in above",
      "N 0 rate A1", "N 0 rate A3:A4", "r+ 0 0 2", "name 0=A5:A6", "name 0=A5:A6",
      "0000" "0000" },
    { "name-name", CALC, "Two give a name another range: the later wins",
      "N 0 rate A1", "N 0 rate A3", "N 0 rate B4", "name 0=B4", "name 0=A3",
      "1000" "0100" },
    { "name-same", CALC, "Two define a name with the same text, each with a number of "
      "his own: only the server sees it and refuses", "t A1 1", "N 1 tax A1",
      "N 5 tax A2", "name 1=A1;name 5=", "name 1=;name 5=A2", "0001" "0010" },
    { "cols-cols", CALC, "Columns are put in while the other sets a width",
      "t B1 2", "c+ 0 0 1", "W 0 1 20", "C1=2", "C1=2", "0000" "0000" },
    { "width-width", CALC, "Two set the width of a column: nobody is told",
      "t B1 2", "W 0 1 12", "W 0 1 20", "width 0.1=20", "width 0.1=12", "0000" "0000" },
    { "prop-rows", CALC, "The print range is set while rows go: refused",
      "t A1 1", "P 0 print A1:B5", "r+ 0 2 1", "%0.print=A1:B5", "%0.print=",
      "0001" "0010" },
    { "prop-plain", CALC, "Two set a property of a sheet: the later wins", "t A1 1",
      "P 0 header left", "P 0 header right", "%0.header=right",
      "%0.header=left", "1000" "0100" },
    { "sheet-sheet", CALC, "Two change the sheets: refused", "t A1 1", "S 1 Two 1",
      "S 0 One 0", "sheets=Sheet1,Two", "sheets=One", "0001" "0010" },
    { "sheet-sort", CALC, "A sheet goes while the other sorts on it",
      "S 1 Two 1;t Two!A1 1;t Two!A2 2", "S 1 - 0", "s Two!A1:A2",
      "sheets=Sheet1", "sheets=Sheet1", "0100" "0100" },
    { "sheet-name", CALC, "A sheet goes while the other gives a name a range on it",
      "S 1 Two 1;N 0 rate A1", "S 1 - 0", "N 0 rate Two!B2",
      "sheets=Sheet1;name 0=", "sheets=Sheet1;name 0=",
      "0100" "0100" },
    { "sort-sort", CALC, "Two sort the same rows: refused", "t A1 1;t A2 2;t A3 3",
      "s A1:A3", "s A1:A2", "A1=3;A2=1", "A1=2;A2=1;A3=3", "0001" "0010" },
    { "move-cell", CALC, "Cells are moved while the other writes one of them",
      "t A1 1;t A2 2;t C1 =A1", "m A1:A2 E1", "t A1 9", "E1=1;A1=9;C1==E1",
      "E1=1;C1==E1", "0000" "0100" },
    /* ---- 1.7.2 ---- */
    { "rec-add", RECORDS, "Two add a record, each with a number of his own", "A one",
      "A anns", "A bobs", "records=3;111=anns;200=bobs",
      "records=3;111=anns;200=bobs", "0000" "0000" },
    { "rec-field", RECORDS, "Two set a field of a record: the later wins", "A one",
      "s 110 0 ann", "s 110 0 bob;s 110 1 b", "110=bob;110.1=b",
      "110=ann;110.1=b", "1000" "0100" },
    { "rec-gone", RECORDS, "A field is set in a record that the other deletes: that "
      "wins in both orders", "A one", "s 110 0 ann", "D 110", "110=", "110=",
      "1000" "1000" },
    { "rec-both", RECORDS, "Two delete the same record: nobody is told",
      "A one;A two", "D 110", "D 110", "records=1", "records=1", "0000" "0000" },
    { "rec-bulk", RECORDS, "Many are added while the other sets a header line",
      "A one", "B 4", "P title all", "records=5;%title=all",
      "records=5;%title=all", "0000" "0000" },
    { "rec-prop", RECORDS, "Two set a header line: the later wins", "A one",
      "P title red", "P title blue", "%title=blue", "%title=red",
      "1000" "0100" },
    { "rec-defs", RECORDS, "Two change the fields: refused", "A one",
      "f more_text:5_More", "F 1 given_text:20_First", "fields=10", "fields=9",
      "0001" "0010" },
    { "rec-def-set", RECORDS, "A field is added while the other sets one", "A one",
      "f more_text:5_More", "s 110 0 bob", "fields=10;110=bob", "fields=10;110=bob",
      "0000" "0000" }
};

static void grants_for(int type)
{
    if (type == WRITE) {
        h_grant(0, "cmt", 10, 19);
        h_grant(1, "cmt", 20, 29);
    } else if (type == RECORDS) {
        h_grant(0, "rec", 110, 119);
        h_grant(0, "rec", 100, 109);
        h_grant(1, "rec", 200, 219);
    }
}

static void pair(const Pair *p)
{
    int k, c, undone;

    h_open(p->name, p->type, 2, p->what);
    for (k = 0; k < 2 && !xf_bad; k++) {
        if (k == 1) {
            line("z");
            ses_close();
            ses_open(ses.name, p->type, 2);
        }
        if (p->type == RECORDS || strstr(p->first, "gi ") != NULL ||
            p->a[0] == 'g')
            grants_for(p->type);
        does(0, p->first);
        h_quiet("");
        does(0, p->a);
        does(1, p->b);
        h_send(k);
        h_send(!k);
        h_serve(k, SES_HOW_PLAIN);
        h_serve(!k, SES_HOW_PLAIN);
        h_quiet(k ? p->bob : p->ann);
        for (c = 0; c < 2; c++)
            h_told(c, p->told[4 * k + c] - '0', p->told[4 * k + 2 + c] - '0');
        for (c = 0; c < 2; c++) {
            undone = doc_can_undo(xf_c[c].d);
            if (undone)
                h_undo(c, 0);
        }
        h_quiet("");
    }
    h_close();
}

/* ================= longer ones ================= */

static void s_typing(void)
{
    h_open("typing", WRITE, 2, "Typing while a batch is under way: one operation, "
           "behind what the other typed; undo and redo take only the own");
    does(0, "i 0 a");
    h_send(0);
    does(0, "i 1 b;+i 2 c;+i 3 d");
    does(1, "i 0 x");
    h_send(1);
    h_serve(0, SES_HOW_PLAIN);
    h_serve(1, SES_HOW_PLAIN);
    h_quiet("text=axbcd");
    h_undo(0, 0);
    h_quiet("text=ax");
    h_undo(0, 0);
    h_quiet("text=x");
    h_undo(0, 0);
    h_undo(0, 1);
    h_undo(0, 1);
    h_quiet("text=axbcd");
    h_close();
}

static void s_undo_text(void)
{
    h_open("undo-write", WRITE, 2, "Undo after the other typed into it, one that comes "
           "out empty, and a step whose first change is gone");
    does(0, "i 0 mine");
    h_quiet("text=mine");
    does(1, "i 2 HIS");
    h_quiet("text=miHISne");
    h_undo(0, 0);
    h_quiet("text=HIS");
    h_undo(0, 1);
    h_quiet("text=miHISne");
    does(1, "d 0 2");
    does(1, "d 3 2");
    h_quiet("text=HIS");
    h_undo(0, 0);
    CHECK_EQ(xf_c[0].told[DOC_L_GONE], 1);
    does(0, "i 3 a;i 4 b;+i 0 c");
    h_quiet("text=cHISab");
    does(1, "d 0 1");
    h_quiet("text=HISab");
    h_undo(0, 0);
    h_quiet("text=HISa");
    does(1, "i 0 -");
    h_quiet("text=-HISa");
    h_undo(0, 1);
    h_quiet("text=-HISab");
    h_close();
}

static void s_undo_calc(void)
{
    h_open("undo-calc", CALC, 2, "Undo of a cell that the other has overwritten, and "
           "of rows that he has written into");
    does(0, "t A1 1;t A2 2;t B1 =A1+A2");
    h_quiet("B1==A1+A2");
    does(0, "t A1 10");
    does(0, "r+ 0 1 1");
    h_quiet("B1==A1+A3");
    does(1, "t A1 20");
    does(1, "t A2 5");
    h_quiet("A1=20;A2=5;A3=2");
    h_undo(0, 0);
    h_quiet("A1=20;A2=2;B1==A1+A2");
    h_undo(0, 0);
    h_quiet("A1=20;A2=2;B1==A1+A2");
    h_undo(1, 0);
    h_undo(1, 0);
    h_quiet("A2=2");
    h_close();
}

static void s_undo_rec(void)
{
    h_open("undo-records", RECORDS, 2, "Undo of a field that the other has set since, "
           "of a deletion, and of many added of which he has deleted one");
    grants_for(RECORDS);
    does(0, "A one;A two");
    h_quiet("records=2;110=one");
    does(0, "s 110 0 ann");
    h_quiet("110=ann");
    does(1, "s 110 0 bob");
    h_quiet("110=bob");
    h_undo(0, 0);
    h_quiet("110=bob");
    does(0, "D 110");
    h_quiet("records=1");
    h_undo(0, 0);
    h_quiet("110=bob");
    does(0, "B 3");
    h_quiet("records=5");
    does(1, "D 101");
    h_quiet("records=4");
    h_undo(0, 0);
    h_quiet("records=2");
    h_undo(1, 0);
    h_quiet("records=3");
    h_close();
}

static void s_again(void)
{
    h_open("rec-again", RECORDS, 3, "Both take back that they deleted the same "
           "record: it would be there twice, so the later is refused");
    grants_for(RECORDS);
    does(0, "A one;A two");
    h_quiet("records=2");
    does(0, "D 110");
    does(1, "D 110");
    h_send(0);
    h_send(1);
    h_quiet("records=1");
    h_undo(0, 0);
    if (doc_can_undo(xf_c[1].d))
        h_undo(1, 0);
    h_quiet("records=2");
    h_close();
}

static void s_role(void)
{
    h_open("refused-role", WRITE, 2, "Refused for the role: his work since goes, too, "
           "the other's stays, and he types on while he waits");
    does(0, "i 0 one_");
    h_quiet("text=one_");
    does(0, "i 4 two_");
    h_send(0);
    does(0, "i 8 three_;d 0 1");
    does(1, "i 4 x");
    h_serve(0, SES_HOW_ROLE);
    h_send(1);
    h_serve(1, SES_HOW_PLAIN);
    while (xf_c[0].in != NULL && !xf_bad)
        h_take(0, SES_HOW_PLAIN);
    does(0, "i 0 +");
    CHECK_EQ(doc_link(xf_c[0].d)->state, DOC_S_RESYNC);
    h_quiet("text=+one_x");
    h_told(0, 0, 1);
    h_undo(0, 0);
    h_undo(0, 0);
    h_quiet("text=one_x");
    h_close();
}

static void s_twice(void)
{
    h_open("refused-twice", CALC, 2, "Refused once more before the others' changes "
           "have come after the first time");
    does(0, "t A5 5");
    h_quiet("A5=5");
    does(0, "r+ 0 0 1");
    does(1, "r+ 0 0 2");
    h_send(0);
    h_send(1);
    h_serve(0, SES_HOW_PLAIN);
    h_serve(1, SES_HOW_PLAIN);
    h_take(1, SES_HOW_PLAIN);           /* it does not go with his own */
    does(1, "r+ 0 1 1");                /* and nor does what he does then */
    h_quiet("A6=5");
    h_told(1, 0, 1);
    h_close();
}

static void s_lost_ack(void)
{
    h_open("break-ack", WRITE, 2, "The line breaks: once before his batch arrives, "
           "once before the answer does");
    does(0, "i 0 a");
    h_send(0);
    h_lose(0);
    does(1, "i 0 x");
    h_send(1);
    h_serve(1, SES_HOW_PLAIN);
    does(0, "i 1 b");
    h_mend(0);
    h_quiet("text=xab");
    does(0, "i 3 c");
    h_send(0);
    h_serve(0, SES_HOW_PLAIN);
    h_lose(0);
    does(0, "i 4 d");
    does(1, "d 0 1");
    h_quiet("text=abcd");
    h_told(0, 0, 0);
    h_close();
}

static void s_dup(void)
{
    h_open("messages-twice", WRITE, 2, "Messages that come twice do nothing");
    does(0, "i 0 a");
    h_send(0);
    h_serve(0, SES_HOW_PLAIN);
    h_serve(0, SES_HOW_AGAIN);
    h_take(1, SES_HOW_PLAIN);
    h_take(1, SES_HOW_AGAIN);
    h_take(0, SES_HOW_PLAIN);
    h_take(0, SES_HOW_AGAIN);
    h_quiet("text=a");
    h_close();
}

static void s_stale(void)
{
    int i;

    h_open("stale", WRITE, 2, "Too far behind for the server: on a live line he sends "
           "once more, after a break it has the batches from its journal");
    line("limit 3 10");
    doc_srv_limit(xf_s, 3, 10);
    does(0, "i 0 a");
    h_send(0);
    for (i = 0; i < 5; i++) {
        does(1, "i 0 x");
        h_send(1);
        h_serve(1, SES_HOW_PLAIN);
        h_take(1, SES_HOW_PLAIN);
    }
    h_serve(0, SES_HOW_PLAIN);
    h_quiet("text=xxxxxa");
    h_lose(0);
    for (i = 0; i < 4; i++) {
        does(1, "d 0 1");
        h_send(1);
        h_serve(1, SES_HOW_PLAIN);
        h_take(1, SES_HOW_PLAIN);
    }
    h_mend(0);
    h_serve(0, SES_HOW_PLAIN);
    h_take(0, SES_HOW_PLAIN);
    CHECK_EQ(doc_link(xf_c[0].d)->state, DOC_S_RESYNC);
    h_quiet("text=xa");
    CHECK_EQ(doc_link(xf_c[0].d)->state, DOC_S_SYNCED);
    h_close();
}

static void s_catchup(void)
{
    char s[20];
    int i;

    h_open("catch-up", CALC, 3, "One is away while the others write 24 batches, then "
           "his own work goes through them");
    does(0, "t A1 1");
    h_quiet("A1=1");
    h_lose(2);
    does(2, "t B3 =SUM(A1:A9);t A4 mine");
    for (i = 0; i < 24; i++) {
        sprintf(s, "t A%d %d", 2 + i % 8, i);
        does(i % 2, s);
        h_send(i % 2);
        h_serve(i % 2, SES_HOW_PLAIN);
        h_take(0, SES_HOW_PLAIN);
        h_take(1, SES_HOW_PLAIN);
    }
    does(0, "r+ 0 0 1");
    h_mend(2);
    h_quiet("A5=mine;B4==SUM(A2:A10);A10=23");
    h_close();
}

static void s_revived(void)
{
    h_open("sug-revived", WRITE, 2, "A suggestion without text: who loads the "
           "document anew gets it, and it comes back with an undo or another range");
    h_grant(0, "cmt", 10, 19);
    does(0, "i 0 abc;gi 1 X");
    h_quiet("text=aXbc");
    does(0, "d 1 1");
    h_quiet("text=abc");
    h_anew(1);
    CHECK_EQ(tx_cmt_count((TxDoc *)doc_model(xf_c[1].d)), 1);
    h_undo(0, 0);
    h_quiet("text=aXbc;#10=1-2:");
    does(0, "d 1 1");
    h_quiet("text=abc");
    h_anew(1);
    does(0, "K 10 0 1");
    h_quiet("#10=0-1:");
    h_close();
}

static void s_mark(void)
{
    h_open("sug-mark", WRITE, 2, "The end of a paragraph that is suggested and in no "
           "suggestion is in the copy that somebody gets");
    does(0, "i 0 ab;j 1 |");
    h_quiet("text=a|b");
    h_anew(1);
    h_quiet("text=a|b;@1=1000");
    h_close();
}

static void s_saved(void)
{
    h_open("saved", WRITE, 2, "Saving under two names moves what is in the journal; "
           "the refusal that follows takes back the right part");
    does(0, "i 0 abc");
    h_quiet("text=abc");
    does(0, "i 3 d");
    h_save(0, 1);
    h_send(0);
    h_save(0, 0);
    h_serve(0, SES_HOW_ROLE);
    h_quiet("text=abc");
    h_told(0, 0, 1);
    h_close();
}

static void s_cancel(void)
{
    h_open("cancel", CALC, 2, "An editor takes back what it had begun: nobody hears "
           "of it, and redo is gone");
    does(0, "t A1 1");
    does(0, "t A1 2");
    h_undo(0, 0);
    /* The second part cannot be done: an array stays whole. */
    does(0, "a C1:C2 =A1:A2");
    ca_begin(&ed, xf_c[0].d);
    tc_b = (CaBook *)doc_model(xf_c[0].d);
    ca_shift(&ed, 0, 0, 0, 5, 1);
    ca_shift(&ed, 0, 0, 0, 1, 1);
    CHECK(ca_end(&ed) != GE_OK);
    h_undo(0, 1);
    h_quiet("A1=1;C1={=A1:A2}");
    h_close();
}

static void s_used_up(void)
{
    h_open("grant-write", WRITE, 1, "The numbers for comments are used up");
    h_grant(0, "cmt", 10, 11);
    does(0, "i 0 abcdef;gi 1 X;gi 4 Y");
    CHECK_EQ(script(0, "gi 7 Z"), GE_RANGE);
    h_grant(0, "cmt", 20, 20);
    does(0, "gi 7 Z");
    h_quiet("text=aXbcYdeZf");
    h_close();
    h_open("grant-calc", CALC, 1, "The numbers for names and sheets are used up");
    h_grant(0, "name", 3, 4);
    h_grant(0, "sheet", 7, 7);
    tc_b = (CaBook *)doc_model(xf_c[0].d);
    CHECK_EQ(ca_grant_take(tc_b, "name"), 3);
    CHECK_EQ(ca_grant_take(tc_b, "name"), 4);
    CHECK_EQ(ca_grant_take(tc_b, "name"), CA_NO_NUMBER);
    does(0, "N 3 tax A1;N 4 rate A2;S 7 Two 1");
    h_quiet("sheets=Sheet1,Two;name 4=A2");
    h_close();
    h_open("grant-records", RECORDS, 2, "The numbers for records are used up; many at "
           "once take theirs from one range");
    h_grant(0, "rec", 10, 12);
    h_grant(0, "rec", 20, 21);
    h_grant(1, "rec", 30, 39);
    does(0, "B 3");
    h_left(0, "rec", 2);
    does(0, "A a;A b");
    h_left(0, "rec", 0);
    does(1, "A c");
    h_quiet("records=6;20=a;21=b;30=c");
    h_close();
}

static void s_limit(void)
{
    h_open("limit-record", RECORDS, 2, "Two fields that fit one by one and not "
           "together: the later is refused when the server applies it");
    grants_for(RECORDS);
    does(0, "A one;l 110 8 3600");
    h_quiet("110=one");
    does(0, "l 110 0 2200");
    does(1, "l 110 1 2200");
    h_send(0);
    h_send(1);
    h_quiet("110.1=");
    h_told(1, 0, 1);
    h_close();
}

static void s_kept(void)
{
    h_open("undo-kept", CALC, 2, "An undo that cannot be had any more: of a sheet that "
           "he has deleted, after the other has added one");
    does(0, "S 1 Two 1");
    h_quiet("sheets=Sheet1,Two");
    does(0, "S 1 - 0");
    h_quiet("sheets=Sheet1");
    does(1, "S 2 Two 1");
    h_quiet("sheets=Sheet1,Two");
    h_undo(0, 0);
    CHECK_EQ(xf_c[0].told[DOC_L_KEPT], 1);
    h_quiet("sheets=Sheet1,Two");
    h_told(0, 0, 0);
    h_close();
}

static void s_five(void)
{
    int c;

    h_open("five", WRITE, 5, "Five type at the same place at once; the server takes "
           "them in the order 3 1 5 2 4");
    does(0, "i 0 []");
    h_quiet("text=[]");
    does(0, "i 1 aa");
    does(1, "i 1 bb");
    does(2, "i 1 cc");
    does(3, "i 1 dd");
    does(4, "i 1 ee");
    for (c = 0; c < 5; c++)
        h_send(c);
    h_serve(2, SES_HOW_PLAIN);
    h_serve(0, SES_HOW_PLAIN);
    h_serve(4, SES_HOW_PLAIN);
    h_serve(1, SES_HOW_PLAIN);
    h_serve(3, SES_HOW_PLAIN);
    h_quiet("text=[ccaaeebbdd]");
    for (c = 0; c < 5; c += 2)
        h_undo(c, 0);
    h_quiet("text=[bbdd]");
    h_close();
}

static const struct {
    const char *name;
    void (*fn)(void);
} longer[] = {
    { "typing", s_typing }, { "undo-write", s_undo_text },
    { "undo-calc", s_undo_calc }, { "undo-records", s_undo_rec },
    { "rec-again", s_again }, { "refused-role", s_role },
    { "refused-twice", s_twice }, { "break-ack", s_lost_ack },
    { "messages-twice", s_dup }, { "stale", s_stale },
    { "catch-up", s_catchup }, { "sug-revived", s_revived },
    { "sug-mark", s_mark }, { "saved", s_saved }, { "cancel", s_cancel },
    { "grants", s_used_up }, { "limit-record", s_limit },
    { "undo-kept", s_kept }, { "five", s_five }
};

static int chosen(const char *name, int n, char **names)
{
    int i;

    for (i = 0; i < n && strcmp(names[i], name) != 0; i++)
        ;
    return n == 0 || i < n;
}

static int hand(int n, char **names)
{
    u16 i;

    for (i = 0; i < GUS_COUNT(pairs); i++)
        if (chosen(pairs[i].name, n, names))
            pair(&pairs[i]);
    for (i = 0; i < GUS_COUNT(longer); i++)
        if (chosen(longer[i].name, n, names))
            longer[i].fn();
    CHECK_EQ(mem_check(), GE_OK);
    mem_shutdown();
    printf("%ld failures\n", gt_fails);
    return gt_fails > 0;
}
