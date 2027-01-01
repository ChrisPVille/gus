/* cdvcard.c -- electronic business cards (vCard; RFC 2426, and what other
 * programs write as version 2.1 and 4.0). The text of a vCard is UTF-8, ours
 * is Latin-1. */
#include "cd_int.h"
#include <string.h>

#define VALUE REC_TEXT_MAX      /* longest value read */
#define FOLD_AT 75              /* bytes of a line written */

/* The UIDs of the cards read, to find the members of groups, which may come
 * after them. */
typedef struct Known {
    u32 uid, id;
} Known;
#define KNOWN 1000              /* in a block */
#define KNOWN_BLOCKS 8
#define GROUPS_MAX 500

typedef struct Card {
    IoRd *r;
    RecDraft *draft;
    const CdMap *map;
    char *line;                 /* VALUE + 128 bytes: a line put together */
    char *val;                  /* VALUE + 1 bytes: a value, decoded */
    char *note;                 /* the same: the notes so far */
    u8 cut;                     /* the line did not fit */
    u32 uid;                    /* uid_hash() of the card's UID, 0: none */
    u8 group;                   /* it is one, and has members */
    Known *known[KNOWN_BLOCKS];
    u16 nknown;
    u32 *gid;                   /* the groups of the file, GROUPS_MAX */
    u16 ngroups;
} Card;
#define LINE_BYTES (VALUE + 128U)

/* ================= reading lines ================= */

/* Adds the next line of the file to c->line from n on. Returns the new
 * length, or -1 at the end of the file. */
static i16 add_line(Card *c, u16 n)
{
    int ch = io_getc(c->r);

    if (ch < 0)
        return -1;
    for (; ch >= 0 && ch != '\n'; ch = io_getc(c->r)) {
        if (ch == '\r' || ch == 0)
            continue;
        if (n < LINE_BYTES - 1)
            c->line[n++] = (char)ch;
        else
            c->cut = 1;
    }
    c->line[n] = 0;
    return (i16)n;
}

/* Reads a property with its continuation lines. Returns 0 at the end. */
static int next_prop(Card *c)
{
    i16 n, more;
    int ch, qp;

    c->cut = 0;
    n = add_line(c, 0);
    if (n < 0)
        return 0;
    qp = gus_strstr(c->line, "QUOTED-PRINTABLE", 1) != NULL;
    for (;;) {
        ch = io_peek(c->r);
        if (ch == ' ' || ch == '\t') {
            (void)io_getc(c->r);
        } else if (qp && n > 0 && c->line[n - 1] == '=') {
            n--;                        /* a soft line break */
        } else {
            return 1;
        }
        more = add_line(c, (u16)n);
        if (more < 0)
            return 1;
        n = more;
    }
}

/* ================= values ================= */

static int hex(int c)
{
    return gus_isdigit(c) ? c - '0' : gus_isxdigit(c)
        ? gus_tolower(c) - 'a' + 10 : -1;
}

/* =41 and the like, in place. */
static void unquote(char *s)
{
    char *q = s;
    int a, b;

    for (; *s; s++) {
        a = *s == '=' && s[1] ? hex((u8)s[1]) : -1;
        b = a >= 0 ? hex((u8)s[2]) : -1;
        if (b >= 0) {
            *q++ = (char)(a << 4 | b);
            s += 2;
        } else {
            *q++ = *s;
        }
    }
    *q = 0;
}

/* UTF-8 to Latin-1 in place. Bytes that are no UTF-8 are taken for Latin-1;
 * what Latin-1 lacks becomes '?'. */
static void from_utf8(char *s)
{
    u8 *p = (u8 *)s, *q = p;
    int more, i;

    while (*p) {
        more = *p >= 0xF0 ? 3 : *p >= 0xE0 ? 2 : *p >= 0xC2 ? 1 : 0;
        for (i = 1; i <= more; i++)
            if ((p[i] & 0xC0) != 0x80)
                break;
        if (more == 0 || i <= more) {
            *q++ = *p++;
        } else {
            *q++ = (u8)(more == 1 && *p <= 0xC3 ? (*p << 6 | (p[1] & 0x3F))
                        : '?');
            p += more + 1;
        }
    }
    *q = 0;
}

/* Copies component i of a value with parts separated by ';' (sep) into
 * c->val, without the backslashes; sep 0: all of it. */
static const char *part(Card *c, const char *s, int i, int sep)
{
    char *q = c->val, *end = c->val + VALUE;

    for (; i > 0 && *s; s++) {
        if (*s == '\\' && s[1])
            s++;
        else if (*s == sep)
            i--;
    }
    for (; *s && *s != sep && q < end; s++) {
        if (*s == '\\' && s[1]) {
            s++;
            *q++ = (char)(*s == 'n' || *s == 'N' ? '\n' : *s);
        } else {
            *q++ = *s;
        }
    }
    *q = 0;
    return c->val;
}

/* Adds a line to the notes. */
static int add_note(Card *c, const char *label, const char *s)
{
    u16 n = (u16)strlen(c->note), k = (u16)strlen(label);

    if (*s == 0)
        return GE_OK;
    if (n + k + strlen(s) + 4 > VALUE)
        return GE_TOOBIG;
    if (n > 0)
        c->note[n++] = '\n';
    if (k > 0) {
        gus_strlcpy(c->note + n, label, (u16)(VALUE - n));
        gus_strlcat(c->note, ": ", VALUE);
        n = (u16)(n + k + 2);
    }
    gus_strlcpy(c->note + n, s, (u16)(VALUE + 1 - n));
    return GE_OK;
}

/* Fills a field; if it has a value already the new one goes to the notes. */
static int put(Card *c, int f, const char *s)
{
    int no = c->map->f[f];

    if (*s == 0)
        return GE_OK;
    if (rec_draft_get(c->draft, no, NULL, 0) > 0)
        return add_note(c, rec_field_info(c->draft->set, no)->label, s);
    return rec_draft_set(c->draft, no, s);
}

/* ================= properties ================= */

static int put_tel(Card *c, const char *params, const char *value)
{
    int f = gus_strstr(params, "FAX", 1) != NULL ? CF_FAX
        : gus_strstr(params, "CELL", 1) != NULL ? CF_MOBILE
        : gus_strstr(params, "HOME", 1) != NULL ? CF_HOME : CF_PHONE;

    if (gus_strnicmp(value, "tel:", 4) == 0)
        value += 4;
    return put(c, f, part(c, value, 0, 0));
}

static int put_address(Card *c, const char *value)
{
    static const u8 to[] = { CF_STREET, CF_CITY, CF_REGION, CF_POSTCODE,
                             CF_COUNTRY };
    char box[80];
    int i, rc = GE_OK;
    char *p;

    /* A post office box, a floor: before the street. */
    gus_strlcpy(box, part(c, value, 0, ';'), sizeof box);
    if (box[0] == 0)
        gus_strlcpy(box, part(c, value, 1, ';'), sizeof box);
    for (i = 0; i < (int)sizeof to && rc == GE_OK; i++) {
        part(c, value, i + 2, ';');
        for (p = c->val; *p; p++)
            if (*p == '\n')
                *p = ' ';
        if (i == 0 && box[0] && strlen(c->val) + sizeof box + 2 < VALUE) {
            if (c->val[0])
                gus_strlcat(c->val, ", ", VALUE);
            gus_strlcat(c->val, box, VALUE);
        }
        rc = put(c, to[i], c->val);
    }
    return rc;
}

/* A birthday or an anniversary. */
static int put_day(Card *c, int f, const char *value)
{
    char day[12];
    const char *v = part(c, value, 0, 0);
    i32 n;

    gus_strlcpy(day, v, sizeof day);
    if (strlen(v) >= 8 && gus_strstr(day, "-", 0) == NULL) {
        memcpy(day + 5, v + 4, 2);      /* 19900517 */
        memcpy(day + 8, v + 6, 2);
        day[4] = day[7] = '-';
    }
    day[10] = 0;
    if (rec_num_parse(REC_T_DATE, "", day, &n))
        return put(c, f, day);
    return add_note(c, rec_field_info(c->draft->set, c->map->f[f])->label, v);
}

/* A name in one piece, if there was no other: the last word is the family's.
 */
static int put_full_name(Card *c, char *full)
{
    char *p, *last = NULL;
    int rc = GE_OK;

    if (*full == 0 ||
        rec_draft_get(c->draft, c->map->f[CF_NAME], NULL, 0) > 0 ||
        rec_draft_get(c->draft, c->map->f[CF_GIVEN], NULL, 0) > 0 ||
        rec_draft_get(c->draft, c->map->f[CF_ORG], NULL, 0) > 0)
        return GE_OK;
    for (p = full; *p; p++)
        if (*p == ' ')
            last = p;
    if (last != NULL) {
        *last = 0;
        rc = put(c, CF_GIVEN, full);
        full = last + 1;
    }
    return rc == GE_OK ? put(c, CF_NAME, full) : rc;
}

static int is(const char *name, const char *want)
{
    return gus_stricmp(name, want) == 0;
}

/* 31 bits, so that they can be kept as an id for a while. */
static u32 uid_hash(const char *s)
{
    u32 h;

    if (gus_strnicmp(s, "urn:uuid:", 9) == 0)
        s += 9;
    h = gus_crc32(0, (const u8 *)s, (u16)strlen(s)) >> 1;
    return h ? h : 1;
}

/* A member of a group: at first the hash of its UID. */
static int put_member(Card *c, const char *value)
{
    const int f = c->map->f[CF_MEMBERS];
    const u32 h = uid_hash(part(c, value, 0, 0));
    u16 n = rec_draft_get(c->draft, f, c->val, VALUE + 1);

    if (n + 12U > VALUE)
        return GE_TOOBIG;
    if (n > 0)
        c->val[n++] = ',';
    gus_utoa(h, c->val + n);
    c->group = 1;
    return rec_draft_set(c->draft, f, c->val);
}

/* A field of the user's own, X-GUS-SHOE-SIZE;X-LABEL="Shoe size": into the
 * field if this book has it, else into the notes. */
static int put_custom(Card *c, const char *name, char *params,
                      const char *value)
{
    char field[REC_NAME_MAX], label[40], text[24];
    const char *p = gus_strstr(params, "X-LABEL=", 1);
    const RecField *r;
    u16 n;
    int f;
    i32 v;

    /* "Fields..." makes names that begin with x_, which is not written. */
    gus_strlcpy(field, "x_", sizeof field);
    for (n = 2; *name && n < sizeof field - 1; name++)
        field[n++] = (char)(*name == '-' ? '_' : gus_tolower((u8)*name));
    field[n] = 0;
    label[0] = 0;
    if (p != NULL) {
        p += 8;
        p += *p == '"';
        for (n = 0; p[n] && p[n] != '"' && p[n] != ';' &&
             n < sizeof label - 1; n++)
            label[n] = p[n];
        label[n] = 0;
        from_utf8(label);
    }
    f = rec_field(c->draft->set, field);
    if (f < 0)
        f = rec_field(c->draft->set, field + 2);
    part(c, value, 0, 0);
    if (f < 0)
        return add_note(c, label[0] ? label : field + 2, c->val);
    r = rec_field_info(c->draft->set, f);
    if (r->type != REC_T_TEXT && r->type != REC_T_MEMO &&
        r->type != REC_T_TAGS && r->type != REC_T_REF &&
        (strlen(c->val) >= sizeof text ||
         !rec_num_parse(r->type, r->args, c->val, &v)))
        return add_note(c, r->label, c->val);
    return rec_draft_set(c->draft, f, c->val);
}

/* One property. full gets the value of FN. */
static int take_prop(Card *c, char *full, u16 size)
{
    char *name = c->line, *value, *params, *p;
    int quoted = 0, rc = GE_OK;

    for (value = name; *value && (quoted || *value != ':'); value++)
        if (*value == '"')
            quoted = !quoted;
    if (*value == 0)
        return GE_OK;
    *value++ = 0;
    params = strchr(name, ';');
    if (params != NULL)
        *params++ = 0;
    else
        params = value - 1;             /* "" */
    p = strrchr(name, '.');             /* "item1.TEL" */
    if (p != NULL)
        name = p + 1;
    if (gus_strstr(params, "QUOTED-PRINTABLE", 1) != NULL)
        unquote(value);
    from_utf8(value);
    if (is(name, "N")) {
        rc = put(c, CF_NAME, part(c, value, 0, ';'));
        if (rc == GE_OK) {
            char given[120];

            gus_strlcpy(given, part(c, value, 1, ';'), sizeof given);
            if (*part(c, value, 2, ';')) {
                gus_strlcat(given, " ", sizeof given);
                gus_strlcat(given, c->val, sizeof given);
            }
            rc = put(c, CF_GIVEN, given);
        }
    } else if (is(name, "FN")) {
        gus_strlcpy(full, part(c, value, 0, 0), size);
    } else if (is(name, "ORG")) {
        rc = put(c, CF_ORG, part(c, value, 0, ';'));
        if (rc == GE_OK)
            rc = add_note(c, "", part(c, value, 1, ';'));
    } else if (is(name, "TITLE")) {
        rc = put(c, CF_TITLE, part(c, value, 0, 0));
    } else if (is(name, "TEL")) {
        rc = put_tel(c, params, value);
    } else if (is(name, "EMAIL")) {
        rc = put(c, CF_EMAIL, part(c, value, 0, 0));
    } else if (is(name, "URL")) {
        rc = put(c, CF_WEB, part(c, value, 0, 0));
    } else if (is(name, "ADR")) {
        rc = put_address(c, value);
    } else if (is(name, "BDAY")) {
        rc = put_day(c, CF_BDAY, value);
    } else if (is(name, "ANNIVERSARY") || is(name, "X-ANNIVERSARY")) {
        rc = put_day(c, CF_ANNIV, value);
    } else if (is(name, "CATEGORIES")) {
        rc = put(c, CF_CAT, part(c, value, 0, 0));
    } else if (is(name, "UID")) {
        c->uid = uid_hash(part(c, value, 0, 0));
    } else if (is(name, "KIND") || is(name, "X-ADDRESSBOOKSERVER-KIND")) {
        if (is(value, "group"))
            rc = rec_draft_set(c->draft, c->map->f[CF_KIND], "group");
    } else if (is(name, "MEMBER") || is(name, "X-ADDRESSBOOKSERVER-MEMBER")) {
        rc = put_member(c, value);
    } else if (gus_strnicmp(name, "X-GUS-", 6) == 0) {
        rc = put_custom(c, name + 6, params, value);
    } else if (is(name, "NOTE")) {
        rc = add_note(c, "", part(c, value, 0, 0));
    } else {
        return GE_OK;                   /* pictures, keys, revisions */
    }
    return c->cut ? GE_TOOBIG : rc;
}

/* Reads up to END:VCARD into the draft. */
static int read_card(Card *c)
{
    char full[120];
    int rc = GE_OK;

    full[0] = 0;
    c->note[0] = 0;
    c->uid = 0;
    c->group = 0;
    while (rc == GE_OK && next_prop(c) &&
           gus_strnicmp(c->line, "END:VCARD", 9) != 0)
        rc = take_prop(c, full, sizeof full);
    /* A group has its name in one piece. */
    if (rc == GE_OK && full[0] &&
        rec_draft_get(c->draft, c->map->f[CF_KIND], NULL, 0) > 0)
        rc = rec_draft_set(c->draft, c->map->f[CF_NAME], full);
    if (rc == GE_OK)
        rc = put_full_name(c, full);
    if (rc == GE_OK && c->note[0])
        rc = rec_draft_set(c->draft, c->map->f[CF_NOTE], c->note);
    return rc;
}

/* Remembers who the card with a UID is. Without memory groups lose members, not
 * the import its contacts. */
static void remember(Card *c, u32 id)
{
    const u16 b = c->nknown / KNOWN;

    if (c->group) {
        if (c->gid == NULL)
            c->gid = (u32 *)mem_palloc(GROUPS_MAX * sizeof(u32));
        if (c->gid != NULL && c->ngroups < GROUPS_MAX)
            c->gid[c->ngroups++] = id;
    }
    if (c->uid == 0 || b >= KNOWN_BLOCKS)
        return;
    if (c->known[b] == NULL)
        c->known[b] = (Known *)mem_palloc(KNOWN * sizeof(Known));
    if (c->known[b] == NULL)
        return;
    c->known[b][c->nknown % KNOWN].uid = c->uid;
    c->known[b][c->nknown % KNOWN].id = id;
    c->nknown++;
}

static u32 who(const Card *c, u32 uid)
{
    u16 i;

    for (i = 0; i < c->nknown; i++)
        if (c->known[i / KNOWN][i % KNOWN].uid == uid)
            return c->known[i / KNOWN][i % KNOWN].id;
    return 0;
}

/* All cards are there: the members of groups are ids from now on. */
static int fill_groups(Doc *d, Card *c)
{
    const RecSet *s = rec_of(d);
    const int f = c->map->f[CF_MEMBERS];
    u32 *id = (u32 *)mem_palloc(CD_MEMBERS * sizeof(u32));
    u16 g, n, i, k;
    int rc = id != NULL ? GE_OK : GE_NOMEM;

    for (g = 0; rc == GE_OK && g < c->ngroups; g++) {
        rec_get(s, rec_find(s, c->gid[g]), f, c->val, VALUE + 1);
        n = cd_ids(c->val, id, CD_MEMBERS);
        for (i = k = 0; i < n; i++) {
            id[k] = who(c, id[i]);
            k = (u16)(k + (id[k] != 0));
        }
        cd_ids_text(id, k, c->val, VALUE + 1);
        rc = rec_set(d, c->gid[g], f, c->val, DOC_JOIN);
    }
    mem_pfree(id);
    return rc;
}

int cd_vcard_read(Doc *d, IoRd *r, u16 *added, RecStepFn step, void *ctx)
{
    RecBulk *bulk = NULL;
    CdMap map;
    Card c;
    int rc = GE_OK, found = 0, end;
    u32 id;

    *added = 0;
    cd_map(&map, rec_of(d));
    memset(&c, 0, sizeof c);
    c.r = r;
    c.map = &map;
    c.line = (char *)mem_palloc(LINE_BYTES);
    c.val = (char *)mem_palloc(VALUE + 1);
    c.note = (char *)mem_palloc(VALUE + 1);
    if (c.line == NULL || c.val == NULL || c.note == NULL)
        rc = GE_NOMEM;
    if (rc == GE_OK)
        rc = rec_draft_new(&c.draft, rec_of(d), REC_NONE);
    if (rc == GE_OK)
        rc = rec_bulk_new(&bulk, d);
    while (rc == GE_OK && next_prop(&c)) {
        if (gus_strstr(c.line, "BEGIN:VCARD", 1) == NULL)
            continue;
        found = 1;
        rec_draft_clear(c.draft);
        rc = read_card(&c);
        if (rc == GE_OK && cd_complete(c.draft, &map)) {
            rc = rec_bulk_add(bulk, c.draft, 0, &id);
            if (rc == GE_OK) {
                ++*added;
                remember(&c, id);
            }
        }
        if (rc == GE_OK && step != NULL)
            rc = step(ctx, *added);
    }
    if (rc == GE_OK)
        rc = io_rd_err(r);
    if (bulk != NULL) {                 /* those there are count already */
        end = rec_bulk_flush(bulk);
        rc = rc == GE_OK ? end : rc;
    }
    if (c.ngroups > 0) {
        end = fill_groups(d, &c);
        rc = rc == GE_OK ? end : rc;
    }
    rec_bulk_free(bulk);
    rec_draft_free(c.draft);
    for (end = 0; end < KNOWN_BLOCKS; end++)
        mem_pfree(c.known[end]);
    mem_pfree(c.gid);
    mem_pfree(c.line);
    mem_pfree(c.val);
    mem_pfree(c.note);
    return rc == GE_OK && !found ? GE_FORMAT : rc;
}

/* ================= writing ================= */

typedef struct Out {
    IoWr *w;
    u16 col;
} Out;

/* A byte of UTF-8; lines are folded, but not inside a character. */
static void put_byte(Out *o, int c)
{
    if (o->col >= FOLD_AT - 2 && (c & 0xC0) != 0x80) {
        IO_PUT_CODE(o->w, "\r\n ");
        o->col = 1;
    }
    io_putc(o->w, c);
    o->col++;
}

/* A text, with what has a meaning in values escaped. commas: they separate
 * values and stay. */
static void put_text(Out *o, const char *s, int commas)
{
    for (; *s; s++) {
        if (*s == '\\' || *s == ';' || (*s == ',' && !commas))
            put_byte(o, '\\');
        if (*s == '\n') {
            put_byte(o, '\\');
            put_byte(o, 'n');
        } else if ((u8)*s >= 0x80) {
            put_byte(o, 0xC0 | (u8)*s >> 6);
            put_byte(o, 0x80 | ((u8)*s & 0x3F));
        } else {
            put_byte(o, *s);
        }
    }
}

static void begin(Out *o, const char *name)
{
    io_puts(o->w, name);
    o->col = (u16)strlen(name);
}

/* ;X-LABEL="Shoe size": */
static void begin_param(Out *o, const char *label)
{
    const char *p;

    for (p = ";X-LABEL=\""; *p; p++)
        put_byte(o, *p);
    for (; *label; label++)
        if (*label != '"') {
            if ((u8)*label >= 0x80) {
                put_byte(o, 0xC0 | (u8)*label >> 6);
                put_byte(o, 0x80 | ((u8)*label & 0x3F));
            } else {
                put_byte(o, *label);
            }
        }
    put_byte(o, '"');
    put_byte(o, ':');
}

static void end(Out *o)
{
    io_puts(o->w, "\r\n");
}

/* The UID of a card: the same each time, and another in another book. */
static void put_uid(Out *o, const RecSet *s, const CdMap *m, RecNo no)
{
    char buf[80];

    cd_name(s, m, no, buf, sizeof buf);
    gus_fmt(buf, sizeof buf, "gus-%lu-%08lx", (unsigned long)rec_id(s, no),
            (unsigned long)gus_crc32(0, (const u8 *)buf, (u16)strlen(buf)));
    put_text(o, buf, 0);
}

/* The members of a group, and the fields of the user's own. */
static void write_more(Out *o, const RecSet *s, const CdMap *m, RecNo no,
                       char *buf)
{
    const char *p;
    char name[REC_NAME_MAX + 8];
    u32 *id;
    u16 n, i, k;
    RecNo at;
    int f, c;

    begin(o, "UID:");
    put_uid(o, s, m, no);
    end(o);
    if (cd_is_group(s, m, no)) {
        IO_PUT_CODE(o->w, "X-ADDRESSBOOKSERVER-KIND:group\r\n");
        rec_get(s, no, m->f[CF_MEMBERS], buf, REC_TEXT_MAX + 1);
        id = (u32 *)mem_palloc(CD_MEMBERS * sizeof(u32));
        n = id != NULL ? cd_ids(buf, id, CD_MEMBERS) : 0;
        for (i = 0; i < n; i++) {
            at = rec_find(s, id[i]);
            if (at == REC_NONE)
                continue;
            begin(o, "X-ADDRESSBOOKSERVER-MEMBER:urn:uuid:");
            put_uid(o, s, m, at);
            end(o);
        }
        mem_pfree(id);
    }
    for (c = 0; (f = cd_custom(s, m, c)) >= 0; c++) {
        if (rec_get(s, no, f, buf, REC_TEXT_MAX + 1) == 0)
            continue;
        gus_strlcpy(name, "X-GUS-", sizeof name);
        p = rec_field_info(s, f)->name;
        gus_strlcat(name, strncmp(p, "x_", 2) == 0 ? p + 2 : p, sizeof name);
        for (k = 6; name[k]; k++)
            name[k] = (char)(name[k] == '_' ? '-' : gus_toupper((u8)name[k]));
        begin(o, name);
        begin_param(o, rec_field_info(s, f)->label);
        put_text(o, buf, 0);
        end(o);
    }
}

static void write_card(Out *o, const RecSet *s, const CdMap *m, RecNo no,
                       char *buf)
{
    static const struct {
        u8 field;
        char name[16];
    } GUS_CODE simple[] = {
        { CF_ORG, "ORG:" }, { CF_TITLE, "TITLE:" },
        { CF_PHONE, "TEL;TYPE=WORK:" }, { CF_HOME, "TEL;TYPE=HOME:" },
        { CF_MOBILE, "TEL;TYPE=CELL:" }, { CF_FAX, "TEL;TYPE=FAX:" },
        { CF_EMAIL, "EMAIL:" }, { CF_WEB, "URL:" }, { CF_BDAY, "BDAY:" },
        { CF_ANNIV, "X-ANNIVERSARY:" },     /* vCard 3.0 has none */
        { CF_CAT, "CATEGORIES:" }, { CF_NOTE, "NOTE:" }
    };
    const u16 size = REC_TEXT_MAX + 1;
    u16 i, k, some = 0;

    IO_PUT_CODE(o->w, "BEGIN:VCARD\r\nVERSION:3.0\r\n");
    begin(o, "N:");
    rec_get(s, no, m->f[CF_NAME], buf, size);
    put_text(o, buf, 0);
    put_byte(o, ';');
    rec_get(s, no, m->f[CF_GIVEN], buf, size);
    put_text(o, buf, 0);
    io_puts(o->w, ";;;");
    end(o);
    begin(o, "FN:");
    cd_name(s, m, no, buf, size);
    put_text(o, buf, 0);
    end(o);
    for (i = 0; i < GUS_COUNT(simple); i++) {
        if (rec_get(s, no, m->f[simple[i].field], buf, size) == 0)
            continue;
        for (k = 0; simple[i].name[k]; k++)
            io_putc(o->w, simple[i].name[k]);
        o->col = k;
        put_text(o, buf, simple[i].field == CF_CAT);
        end(o);
    }
    for (i = CF_STREET; i <= CF_COUNTRY; i++)
        some = (u16)(some | rec_get(s, no, m->f[i], buf, size));
    if (some) {
        begin(o, "ADR:;");
        for (i = CF_STREET; i <= CF_COUNTRY; i++) {
            put_byte(o, ';');
            rec_get(s, no, m->f[i], buf, size);
            put_text(o, buf, 0);
        }
        end(o);
    }
    write_more(o, s, m, no, buf);
    IO_PUT_CODE(o->w, "END:VCARD\r\n");
}

int cd_vcard_write(RecView *v, IoWr *w)
{
    const RecSet *s = rec_view_set(v);
    char *buf = (char *)mem_palloc(REC_TEXT_MAX + 1);
    CdMap map;
    Out o;
    u16 row;

    if (buf == NULL)
        return GE_NOMEM;
    cd_map(&map, s);
    rec_view_finish(v);
    o.w = w;
    o.col = 0;
    for (row = 0; row < rec_view_count(v) && w->err == GE_OK; row++)
        write_card(&o, s, &map, rec_view_at(v, row), buf);
    mem_pfree(buf);
    return io_wr_err(w);
}

int cd_vcard_one(const RecSet *s, RecNo no, IoWr *w)
{
    char *buf = (char *)mem_palloc(REC_TEXT_MAX + 1);
    CdMap map;
    Out o;

    if (buf == NULL)
        return GE_NOMEM;
    cd_map(&map, s);
    o.w = w;
    o.col = 0;
    write_card(&o, s, &map, no, buf);
    mem_pfree(buf);
    return io_wr_err(w);
}
