/* cdtext.c -- names and addresses made of the fields of a contact. */
#include "cd_int.h"
#include "gusres.h"
#include <string.h>

static const char *const names[CF_COUNT] = {
    "name", "given", "org", "title", "phone", "home", "mobile", "fax",
    "email", "web", "street", "city", "region", "postcode", "country", "bday",
    "cat", "note", "anniv", "kind", "members"
};

void cd_map(CdMap *m, const RecSet *s)
{
    int i;

    /* A file always has them all: opening it adds what is missing. */
    for (i = 0; i < CF_COUNT; i++)
        m->f[i] = (u8)rec_field(s, names[i]);
}

/* Adds a field to a text, after `sep` if there is something before it. */
static void append(const RecSet *s, const CdMap *m, RecNo no, int f,
                   const char *sep, char *buf, u16 size)
{
    u16 n = (u16)strlen(buf), k = n ? (u16)strlen(sep) : 0;

    if (n + k + 1U >= size)
        return;
    if (rec_get(s, no, m->f[f], buf + n + k, (u16)(size - n - k)) > 0)
        memcpy(buf + n, sep, k);
    else
        buf[n] = 0;
}

void cd_sort_name(const RecSet *s, const CdMap *m, RecNo no, char *buf,
                  u16 size)
{
    buf[0] = 0;
    append(s, m, no, CF_NAME, "", buf, size);
    append(s, m, no, CF_GIVEN, ", ", buf, size);
}

void cd_name(const RecSet *s, const CdMap *m, RecNo no, char *buf, u16 size)
{
    buf[0] = 0;
    append(s, m, no, CF_GIVEN, "", buf, size);
    append(s, m, no, CF_NAME, " ", buf, size);
}

int cd_address(const RecSet *s, const CdMap *m, RecNo no, int i, char *buf,
               u16 size)
{
    static const u8 lines[][3] = {
        { CF_GIVEN, CF_NAME, CF_COUNT }, { CF_ORG, CF_COUNT, 0 },
        { CF_STREET, CF_COUNT, 0 }, { CF_POSTCODE, CF_CITY, CF_REGION },
        { CF_COUNTRY, CF_COUNT, 0 }
    };
    char first[80];
    u16 k;
    int j;

    first[0] = 0;
    for (k = 0; k < GUS_COUNT(lines); k++) {
        buf[0] = 0;
        for (j = 0; j < 3 && lines[k][j] != CF_COUNT; j++)
            append(s, m, no, lines[k][j], " ", buf, size);
        if (k == 0)
            gus_strlcpy(first, buf, sizeof first);
        /* The name of a card for a company is that of the company. */
        if (buf[0] == 0 || (k == 1 && strcmp(buf, first) == 0))
            continue;
        if (i-- == 0)
            return 1;
    }
    buf[0] = 0;
    return 0;
}

int cd_card_line(const RecSet *s, const CdMap *m, RecNo no, int i, char *buf,
                 u16 size)
{
    u16 n;
    int f, k;

    for (k = 0; cd_address(s, m, no, k, buf, size); k++)
        if (i-- == 0)
            return 1;
    for (f = CF_TITLE; ; f++) {
        if (f >= CF_STREET && f <= CF_COUNTRY)
            continue;
        /* Fields of the user's own come after those that are known. */
        k = f < CF_KIND ? m->f[f] : cd_custom(s, m, f - CF_KIND);
        if (k < 0)
            break;
        if (rec_get(s, no, k, buf, size) == 0 || i-- > 0)
            continue;
        n = gus_fmt(buf, size, "%s: ", rec_field_info(s, k)->label);
        rec_get(s, no, k, buf + n, (u16)(size - n));
        for (; *buf; buf++)
            if (*buf == '\n')
                *buf = ' ';
        return 1;
    }
    return cd_member_line(s, m, no, i, buf, size);
}

int cd_complete(RecDraft *r, const CdMap *m)
{
    char *buf;

    if (rec_draft_get(r, m->f[CF_NAME], NULL, 0) > 0 ||
        rec_draft_get(r, m->f[CF_GIVEN], NULL, 0) > 0)
        return 1;
    if (rec_draft_get(r, m->f[CF_ORG], NULL, 0) == 0)
        return 0;
    buf = (char *)mem_palloc(REC_TEXT_MAX + 1);
    if (buf != NULL) {
        rec_draft_get(r, m->f[CF_ORG], buf, REC_TEXT_MAX + 1);
        (void)rec_draft_set(r, m->f[CF_NAME], buf);
        mem_pfree(buf);
    }
    return 1;
}

static int print_line(void *ctx, RecNo no, int i, char *buf, u16 size)
{
    const CdPrint *c = (const CdPrint *)ctx;
    const int labels = c->print->kind >= REC_P_LABELS;

    if (labels && cd_is_group(c->set, &c->map, no))
        return 0;
    return (labels ? cd_address : cd_card_line)(c->set, &c->map, no, i,
                                                   buf, size);
}

void cd_print_setup(RecPrint *p, CdPrint *c, RecView *v, int kind)
{
    static const u8 cols[][2] = {
        { CF_NAME, 18 }, { CF_GIVEN, 14 }, { CF_ORG, 22 }, { CF_PHONE, 18 },
        { CF_MOBILE, 18 }, { CF_EMAIL, 26 }
    };
    u16 i;

    memset(p, 0, sizeof *p);
    c->set = rec_view_set(v);
    cd_map(&c->map, c->set);
    c->print = p;
    if (!cards_me(CARDS_ADDRESS, c->sender, sizeof c->sender))
        c->sender[0] = 0;
    p->sender = c->sender;
    p->view = v;
    p->kind = (u8)kind;
    gus_strlcpy(c->title, tui_str(STR_CD_PRINT_TITLE), sizeof c->title);
    p->title = c->title;
    p->line = print_line;
    p->ctx = c;
    p->ncols = GUS_COUNT(cols);
    for (i = 0; i < GUS_COUNT(cols); i++) {
        p->col[i].field = c->map.f[cols[i][0]];
        p->col[i].width = cols[i][1];
    }
}
