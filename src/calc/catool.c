/* catool.c -- the definitions of crosstabs, what-if tables and queries: each
 * is a property of the sheet where its results are, "cross1", with words like
 * those of a chart (docs/formats/gc.md). Words that are ranges move along
 * with their cells. */
#include "ca_int.h"
#include "ca_more.h"
#include "ca_rule.h"
#include "guschart.h"

#define WORD_MAX_ (2 * FM_NAME_MAX + 40)

void ca_tool_key(char *key, const char *kind, u16 no)
{
    strcpy(key, kind);
    gus_utoa(no, key + strlen(kind));
}

/* The number of a property of this kind; 0: it is another one. */
static u16 number_of(const char *key, const char *kind)
{
    const u16 n = (u16)strlen(kind);
    i32 v;

    if (strncmp(key, kind, n) != 0 || !gus_isdigit((u8)key[n]) ||
        gus_atoi(key + n, &v) != (int)strlen(key + n) || v < 1 || v > 9999)
        return 0;
    return (u16)v;
}

u16 ca_tool_next(const CaBook *b, u8 sheet, const char *kind, u16 after)
{
    const CaProp *q;
    u16 no, best = 0;

    for (q = b->props; q != NULL; q = q->next) {
        if (q->sheet != sheet)
            continue;
        no = number_of(q->key, kind);
        if (no > after && (best == 0 || no < best))
            best = no;
    }
    return best;
}

u16 ca_tool_new(const CaBook *b, u8 sheet, const char *kind)
{
    u16 no = 1, k = 0;

    if (b->grants != NULL)
        return ca_grant_take(b, kind);
    while ((k = ca_tool_next(b, sheet, kind, k)) == no)
        no++;
    return no;
}

void ca_tool_word(char *buf, u16 size, const char *key, const char *value)
{
    (void)ch_put(buf, size, key, value);
}

void ca_tool_range(const CaBook *b, char *buf, u16 size, const char *key,
                   const FmRange *r)
{
    char text[WORD_MAX_];

    (void)ca_range_text(b, r, 1, 0, text, sizeof text);
    ca_tool_word(buf, size, key, text);
}

int ca_tool_get(const CaBook *b, u8 sheet, const char *text, const char *key,
                FmRange *r)
{
    char val[WORD_MAX_];

    if (!ca_word(text, key, val, sizeof val))
        return GE_NOTFOUND;
    return ca_range_parse(b, val, sheet, r);
}

/* ================= moving along ================= */

static const char *kind_of(int i)
{
    return i == 0 ? "cross" : i == 1 ? "whatif" : "query";
}

static int is_range(const char *word)
{
    return strcmp(word, "list") == 0 || strcmp(word, "to") == 0 ||
        strcmp(word, "was") == 0 || strcmp(word, "range") == 0 ||
        strcmp(word, "in1") == 0 || strcmp(word, "in2") == 0;
}

/* A range that may still name sheet id as `was`. */
static int parse(const CaBook *b, const char *s, u8 sheet, u8 id,
                 const char *was, FmRange *r)
{
    char name[2 * FM_NAME_MAX + 4];
    const char *p = strrchr(s, '!'), *q;
    u16 n = 0;

    if (was != NULL && p != NULL) {
        for (q = s + (*s == '\''); q < p && n < sizeof name - 1; q++) {
            if (*q == '\'' && *++q != '\'')
                break;
            name[n++] = *q;
        }
        name[n] = 0;
        if (gus_stricmp(name, was) == 0)
            return ca_range_parse(b, p + 1, id, r);
    }
    return ca_range_parse(b, s, sheet, r);
}

/* Writes the text again. 1: it is another one; -1: it has lost what it needs. */
static int again(CaBook *b, const char *text, u8 sheet, const FmAdjust *a,
                 u8 id, const char *was, char *out)
{
    const char *s = text;
    char word[16], val[CA_TOOL_MAX];
    FmRange r;
    int rc;

    *out = 0;
    while ((rc = ch_next(&s, word, sizeof word, val, sizeof val)) == 1) {
        if (is_range(word) && parse(b, val, sheet, id, was, &r) == GE_OK) {
            if (a != NULL && r.sheet == a->area.sheet &&
                fm_range_adjust(&r, a) == FM_ADJ_GONE) {
                if (strcmp(word, "was") == 0)
                    continue;
                return -1;
            }
            ca_tool_range(b, out, CA_TOOL_MAX, word, &r);
        } else {
            ca_tool_word(out, CA_TOOL_MAX, word, val);
        }
    }
    return rc == 0 && strcmp(out, text) != 0;
}

static void change_all(CaEdit *e, const FmAdjust *a, u8 id, const char *was)
{
    char *out = NULL, key[16];
    int rc, i;
    u16 no;
    u8 sheet;

    for (sheet = 0; sheet < CA_SHEETS; sheet++)
        for (i = 0; i < 3 && ca_sheet(e->b, sheet) != NULL; i++)
            for (no = 0; e->rc == GE_OK && (no = ca_tool_next(e->b, sheet,
                                                 kind_of(i), no)) != 0; ) {
                if (out == NULL && (out = mem_palloc(CA_TOOL_MAX)) == NULL) {
                    e->rc = GE_NOMEM;
                    return;
                }
                ca_tool_key(key, kind_of(i), no);
                rc = again(e->b, ca_prop(e->b, sheet, key), sheet, a, id, was,
                           out);
                if (rc != 0)
                    ca_set_prop(e, sheet, key, rc < 0 ? NULL : out);
            }
    mem_pfree(out);
}

void ca_tools_adjust(CaEdit *e, const FmAdjust *a)
{
    change_all(e, a, 0, NULL);
}

void ca_tools_renamed(CaEdit *e, u8 id, const char *was)
{
    if (strcmp(ca_sheet(e->b, id)->name, was) != 0)
        change_all(e, NULL, id, was);
}
